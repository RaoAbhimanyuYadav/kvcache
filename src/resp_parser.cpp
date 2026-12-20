#include <resp_parser.hpp>

#include <charconv>
#include <system_error>


void print_server_string(const std::string& server_data) {
    std::cout<<server_data.size()<<std::endl;
    for (char c : server_data) {
        if (c == '\r') {
            std::cout << "\\r";
        } else if (c == '\n') {
            std::cout << "\\n"; // Prints \n text, then an actual newline for readability
        } else {
            std::cout << c;
        }
    }
    std::cout<<std::endl;
}
RESPParser::RESPParser() {}

void RESPParser::feed(const char* chunk, std::size_t size){
    if (pos >= data.size()) {
        clear();
    } else if (pos >= kParserCompactionThreshold && pos >= data.size() / 2) {
        // Compact only after a meaningful prefix has been consumed. This
        // avoids shifting the remaining pipeline once for every parsed frame.
        data.erase(0, pos);
        pos = 0;
    }

    data.append(chunk, size);
}

RESPObj RESPParser::create_error_response(std::string_view err){
    print_server_string(data.substr(0, std::min(100, (int)data.size())));
    std::cerr<<"Error in Parse, "<<err<<"\n";
    pos = data.size();
    return RESPObj{
        RESPArray{
            RESPObj{"ERR"}, RESPObj{(std::string)err}
        }
    };
    // Report a malformed frame once and discard the buffered remainder.
    // The server closes this connection after receiving the error object.
}

ParseResult RESPParser::try_parse(RESPObj &out_obj){
    if(pos == data.size()) return ParseResult::Failure;
    size_t saved_pos = pos;
    try{
        out_obj = parse();
        return ParseResult::Success;
    }catch(const IncompleteFrameException&){
        pos = saved_pos;
        return ParseResult::Failure;
    }catch(const MalformedFrameException& err){
        out_obj = create_error_response(err.what());
        return ParseResult::Rejection;
    }catch(const ThresholdExceedFrameException& err){
        out_obj = create_error_response(err.what());
        return ParseResult::Rejection;
    }catch(...){
        out_obj = create_error_response("INVALID RESP FORMAT");
        return ParseResult::Rejection;
    }
}

ParseResult RESPParser::try_parse_command(std::vector<std::string_view>& out_args, std::string_view& err_out) {
    out_args.clear();
    if (pos >= data.size()) return ParseResult::Failure;

    const std::size_t saved_pos = pos;
    const char* buf = data.data();
    const std::size_t n = data.size();

    // Helper: read integer line ending in \r\n without exceptions
    auto read_int_line = [&](std::int64_t& val) -> ParseResult {
        const std::size_t start = pos;
        const std::size_t max_end = std::min(n, start + kMaxRespLineLength + 2);
        std::size_t crlf = start;
        while (crlf + 1 < max_end) {
            if (buf[crlf] == '\r' && buf[crlf + 1] == '\n') break;
            ++crlf;
        }
        if (crlf + 1 >= max_end) {
            if (n - start > kMaxRespLineLength) {
                err_out = "RESP line exceeds the maximum length";
                return ParseResult::Rejection;
            }
            return ParseResult::Failure; // incomplete
        }
        auto [ptr, ec] = std::from_chars(buf + start, buf + crlf, val);
        if (ec != std::errc{} || ptr != buf + crlf) {
            err_out = "Expected a valid integer";
            return ParseResult::Rejection;
        }
        pos = crlf + 2;
        return ParseResult::Success;
    };

    // Expect RESP Array: *<count>\r\n
    if (buf[pos++] != '*') {
        err_out = "Expected RESP array";
        pos = n;
        return ParseResult::Rejection;
    }

    std::int64_t count = 0;
    ParseResult st = read_int_line(count);
    if (st != ParseResult::Success) {
        pos = (st == ParseResult::Failure) ? saved_pos : n;
        return st;
    }
    if (count <= 0 || count > kMaxArrayLength) {
        err_out = "Invalid array length";
        pos = n;
        return ParseResult::Rejection;
    }

    // Parse each bulk string: $<len>\r\n<payload>\r\n
    for (std::int64_t i = 0; i < count; ++i) {
        if (pos >= n) {
            pos = saved_pos;
            return ParseResult::Failure;
        }
        if (buf[pos++] != '$') {
            err_out = "Expected bulk string";
            pos = n;
            return ParseResult::Rejection;
        }

        std::int64_t len = 0;
        st = read_int_line(len);
        if (st != ParseResult::Success) {
            pos = (st == ParseResult::Failure) ? saved_pos : n;
            return st;
        }
        if (len < 0 || len > kMaxBulkStringLength) {
            err_out = "Invalid bulk string length";
            pos = n;
            return ParseResult::Rejection;
        }

        const std::size_t payload_len = static_cast<std::size_t>(len);
        if (n - pos < payload_len + 2) {
            pos = saved_pos;
            return ParseResult::Failure; // incomplete frame
        }

        const char* payload_ptr = buf + pos;
        pos += payload_len;
        if (buf[pos] != '\r' || buf[pos + 1] != '\n') {
            err_out = "Malformed Bulk String: missing trailing CRLF";
            pos = n;
            return ParseResult::Rejection;
        }
        pos += 2;

        // Zero copy: just stores (pointer, length)
        out_args.emplace_back(payload_ptr, payload_len);
    }

    return ParseResult::Success;
}


RESPObj RESPParser::parse(std::size_t depth){
    if (depth > kMaxNestingDepth) {
        throw ThresholdExceedFrameException("RESP nesting limit exceeded");
    }
    if(pos == data.size()) throw IncompleteFrameException();
    if(pos > data.size()) throw MalformedFrameException("Unexpected end of data stream");
    
    char type_byte = data[pos++];
    switch(type_byte){
        case '+': return RESPObj{ parse_simple_string() };
        case '-': return RESPObj{ parse_error() };
        case ':': return RESPObj{ parse_integer() };
        case '$': return parse_bulk_string() ;
        case '*': return parse_array(depth) ;
        default: throw MalformedFrameException("Unknow Resp type byte: " + std::to_string(type_byte));
    }
}

/* carriage return line feed*/
std::string_view RESPParser::read_until_crlf(){
    size_t crlf_idx = data.find("\r\n", pos);
    if(crlf_idx == std::string::npos){
        if (data.size() - pos > kMaxRespLineLength) {
            throw ThresholdExceedFrameException("RESP line exceeds the maximum length");
        }
        throw IncompleteFrameException();
    }
    if (crlf_idx - pos > kMaxRespLineLength) {
        throw ThresholdExceedFrameException("RESP line exceeds the maximum length");
    }
    std::string_view line = std::string_view(data).substr(pos, crlf_idx - pos);
    pos = crlf_idx + 2;
    return line;
}

std::string RESPParser::parse_simple_string(){
    return std::string(read_until_crlf());
}
std::string RESPParser::parse_error(){
    return "Error: " + std::string(read_until_crlf());
}

int64_t RESPParser::parse_integer(){
    const std::string_view line = read_until_crlf();
    if (line.empty()) throw MalformedFrameException("Expected a valid integer");

    std::int64_t value = 0;
    const char* begin = line.data();
    const char* end = begin + line.size();
    const auto result = std::from_chars(begin, end, value);
    if (result.ec != std::errc{} || result.ptr != end) {
        throw MalformedFrameException("Expected a valid integer");
    }
    return value;
}
RESPObj RESPParser::parse_bulk_string(){
    const std::int64_t len = parse_integer();
    if (len == -1) return RESPObj{nullptr};
    if (len < 0) throw MalformedFrameException("Invalid bulk string length");
    if (len > kMaxBulkStringLength) {
        throw ThresholdExceedFrameException("Bulk string exceeds the maximum length");
    }

    const std::size_t payload_len = static_cast<std::size_t>(len);
    if (pos > data.size() || data.size() - pos < payload_len ||
        data.size() - pos - payload_len < 2) {
        throw IncompleteFrameException();
    }
    std::string payload(data.substr(pos, payload_len));
    pos += payload_len;
    if(data.substr(pos, 2) != "\r\n"){
        throw MalformedFrameException("Malformed Bulk String: missing trailing CRLF");
    }
    pos += 2;
    return RESPObj{payload};
}
RESPObj RESPParser::parse_array(std::size_t depth){
    const std::int64_t size = parse_integer();
    if (size == -1) return RESPObj{nullptr};
    if (size < 0) throw MalformedFrameException("Invalid array length");
    if (size > kMaxArrayLength) {
        throw ThresholdExceedFrameException("Array exceeds the maximum element count");
    }

    RESPArray currentArray;
    currentArray.reserve(static_cast<std::size_t>(size));
    for(std::int64_t i = 0; i < size; ++i){
        currentArray.push_back(parse(depth + 1));
    }
    return RESPObj{currentArray};
}

void  RESPParser::extract_resp_obj(const RESPObj &obj, int depth) const{
    std::string indent(2*depth, ' ');
    visit(overloaded {
        [&](const std::string &str){
            std::cout<<indent<<str<<std::endl;
        },
        [&](const RESPArray &vec){
            for(const RESPObj& cur:vec){
                extract_resp_obj(cur, depth+1);
            }
        },
        [&](const int64_t val){
            std::cout<<indent<<val<<std::endl;
        },
        [&](std::nullptr_t ){
            std::cout<<indent<<"NULL\n";
        }
    }, obj.value);
}

std::vector<std::string> RESPParser::get_command_array(const RESPObj &obj) const{
    return std::visit([](auto &&arg) -> std::vector<std::string>{
        using T = std::decay_t<decltype(arg)>;
        if constexpr (std::is_same_v<T, RESPArray>){
            std::vector<std::string> rv;
            for(const auto &item: arg){
                if (std::holds_alternative<std::string>(item.value)){
                    rv.push_back(std::get<std::string>(item.value));
                }else {
                    std::cout<<"REQUEST:: Array Element are not string\n";
                    return {};
                }
            }
            return rv;
        }else{
            std::cout<<"REQUEST:: Parsed obj is not array\n"; 
        }
        return {};
    }, obj.value);
}

void print_resp(const RESPObj &obj){
    std::visit([](auto &&arg){
        using T = std::decay_t<decltype(arg)>;
        if constexpr (std::is_same_v<T, std::string>){
            std::cout << "String/Error :" << arg << "\n";
        }else if constexpr (std::is_same_v<T, int64_t>){
            std::cout << "Integer: " << arg << "\n";
        }else if constexpr (std::is_same_v<T, RESPArray>) {
            std::cout << "Array [ \n";
            for (const auto& item : arg) {
                std::cout << "  ";
                print_resp(item);
            }
            std::cout << "]\n";
        }
    }, obj.value);
}


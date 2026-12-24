#include "query_executer.hpp"

bool QueryExecuter::execute(const std::vector<std::string_view> &args, std::string &output_buffer){
    try{
        try_execution(args, output_buffer);
    }catch(const InvalidNumberOfArgumentsExecption& err){
        output_buffer.append(err.what());
        return false;
    }catch(const InvalidArgumentsLengthExecption& err){
        output_buffer.append(err.what());
        return false;
    }catch(const FailedToExecuteExecption& err){
        output_buffer.append(err.what());
        return false;
    }
    return true;
}

bool QueryExecuter::try_execution(const std::vector<std::string_view> &args, std::string &output_buffer){
    // for(const auto&s:args) std::cout<<s<<" "; std::cout<<std::endl;
    if(args.size() == 0) throw InvalidNumberOfArgumentsExecption();
    const std::string_view cmd = args[0];
    if(cmd == "PING"){
        if(args.size() != 1) throw InvalidNumberOfArgumentsExecption();
        output_buffer.append("+PONG\r\n");
        return true;
    }
    if(cmd == "SET") {
        if(args.size() != 3) throw InvalidNumberOfArgumentsExecption();
        if(args[1].size() > kMaxKeySize || args[2].size() > kMaxValueSize) throw InvalidArgumentsLengthExecption();
        if(store.set_key_value(args[1], args[2])){
            output_buffer.append("+OK\r\n");
            return true;
        }
        throw FailedToExecuteExecption(std::string("Tried but failed, ").append(cmd));
    }
    if(cmd == "GET"){
        if(args.size() != 2) throw InvalidNumberOfArgumentsExecption();
        if(args[1].size() > kMaxKeySize) throw InvalidArgumentsLengthExecption();
        std::optional<std::string_view> value = store.get_value(args[1]);
        if(value){
            char len_buf[kMaxValueSizeDigits + 1]; 
            auto [ptr, ec] = std::to_chars(len_buf, len_buf + sizeof(len_buf), value->size());
            output_buffer.push_back('$');
            output_buffer.append(len_buf, ptr - len_buf);
            output_buffer.append("\r\n", 2);
            output_buffer.append(value->data(), value->size());
            output_buffer.append("\r\n", 2);
        }else{
            output_buffer.append("$-1\r\n", 5);
        }
        return true;
    }
    if(cmd == "DEL"){
        if(args.size() != 2) throw InvalidNumberOfArgumentsExecption();
        if(args[1].size() > kMaxKeySize) throw InvalidArgumentsLengthExecption();
        auto success = store.del_key_val(args[1]);
        if(success){
            output_buffer.append(":1\r\n");
        }else{
            output_buffer.append(":0\r\n");
        }
        return true;
    }
    if(cmd == "EXISTS"){
        if(args.size() != 2) throw InvalidNumberOfArgumentsExecption();
        if(args[1].size() > kMaxKeySize) throw InvalidArgumentsLengthExecption();
        auto success = store.exists_key(args[1]);
        if(success){
            output_buffer.append(":1\r\n");
        }else{
            output_buffer.append(":0\r\n");
        }
        return true;
    }
    if(cmd == "ERR"){
        if (args.size() < 2) throw InvalidNumberOfArgumentsExecption(); // guard args[1] access
        output_buffer.append("-ERR ");
        output_buffer.append(args[1]);
        output_buffer.append("\r\n");
        return true;
    }
    std::cerr<<"User try to run this command: "<<cmd<<"\n";
    throw FailedToExecuteExecption(cmd);
}
    

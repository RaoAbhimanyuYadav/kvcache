#pragma once

#include <iostream>
#include <cstring>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/epoll.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <string>
#include <cerrno>
#include <string_view>
#include <vector>
#include <memory>
#include <unordered_map>

#include "parser_strategy.hpp"
#include "resp_parser.hpp"
#include "query_executer.hpp"
#include "global.hpp"

struct ClientContext{
    int client_fd;
    std::string output_buffer;
    std::unique_ptr<ParserStrategy> input_parser;
    bool writer_blocked;
    bool close_after_write;
    uint output_offset = 0;
    ClientContext():client_fd(-1), writer_blocked(false), close_after_write(false){
        output_buffer.reserve(kBufferSize);
    }
    ClientContext(int client_fd, std::string_view parser):client_fd(client_fd), writer_blocked(false), close_after_write(false){
        if(parser == "RESP"){
            input_parser = std::make_unique<RESPParser>();
        }
        output_buffer.reserve(kBufferSize);
    }
};

class PollingServer{
    int port;
    std::string server_ip;
    int server_fd = -1;
    int epoll_fd = -1;
    std::vector<epoll_event> events;
    std::unordered_map<int, ClientContext> client_data;
    std::string parser_method;
    std::unique_ptr<QueryExecuter> query_executer;
    std::vector<std::string_view> cmd_args;

    void set_addr_reuse_opt();

    void accept_connections();

    void close_connection(ClientContext* context);

    bool read_data(ClientContext* context);

    bool write_data(ClientContext* context, bool from_read = false);

    public:
    
    PollingServer();
    PollingServer(std::string_view ip, const int port);
    ~PollingServer();

    int init();

    void run();
    bool set_parser_type(std::string_view type);
};




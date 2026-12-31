#pragma once
// Include before Windows.h. Only host-local IPC. An authenticated transport
// terminates outside the renderer, which must never block on external I/O.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <array>
#include <cstddef>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace ge::platform {
struct SocketRuntime {
    SocketRuntime(){ WSADATA data{}; if(WSAStartup(MAKEWORD(2,2),&data)) throw std::runtime_error("Winsock startup failed"); }
    SocketRuntime(const SocketRuntime&)=delete;
    ~SocketRuntime(){ WSACleanup(); }
};
class LoopbackSocket {
    SOCKET fd_=INVALID_SOCKET;
    static sockaddr_in endpoint(unsigned short port){
        sockaddr_in addr{};addr.sin_family=AF_INET;
        addr.sin_port=htons(port);addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);return addr;
    }
    bool attach(SOCKET fd){
        close();
        if(fd==INVALID_SOCKET)return false;
        fd_=fd;u_long on=1;
        if(ioctlsocket(fd_,FIONBIO,&on)){close();return false;}
        const int yes=1;
        setsockopt(fd_,IPPROTO_TCP,TCP_NODELAY,reinterpret_cast<const char*>(&yes),sizeof(yes));
        return true;
    }
public:
    LoopbackSocket()=default;
    LoopbackSocket(const LoopbackSocket&)=delete;
    ~LoopbackSocket(){close();}
    explicit operator bool()const{return fd_!=INVALID_SOCKET;}
    void close(){ if(*this)closesocket(std::exchange(fd_,INVALID_SOCKET)); }
    void listenOn(unsigned short port){
        auto target=endpoint(port);
        if(!port||!attach(socket(AF_INET,SOCK_STREAM,0)))throw std::runtime_error("Invalid room socket");
        int on=1;
        if(setsockopt(fd_,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<const char*>(&on),sizeof(on))
           ||bind(fd_,reinterpret_cast<const sockaddr*>(&target),sizeof(target))||listen(fd_,8))
            throw std::runtime_error("Room port in use");
    }
    bool acceptInto(LoopbackSocket& dst){
        return dst.attach(accept(fd_,nullptr,nullptr));
    }
    bool dial(unsigned short port){
        auto addr=endpoint(port);
        auto fd=socket(AF_INET,SOCK_STREAM,0);
        if(fd==INVALID_SOCKET)return false;
        // The local listener is created by the launcher before game startup.
        if(connect(fd,reinterpret_cast<const sockaddr*>(&addr),sizeof(addr))){closesocket(fd);return false;}
        return attach(fd);
    }
    int transfer(bool write,char* base,int count){
        const int n=write?send(fd_,base,count,0):recv(fd_,base,count,0);
        if(n>0)return n;
        if(n==SOCKET_ERROR&&WSAGetLastError()==WSAEWOULDBLOCK)return 0;
        close();return 0;
    }
};
// Retain partial records. Never buffer an unbounded queue for a slow reader.
template<class Input,class Output> struct RecordChannel {
    static_assert(std::is_trivially_copyable_v<Input>&&std::is_trivially_copyable_v<Output>);
    LoopbackSocket socket;
    Input incoming{};Output outgoing{};
    int readBytes{},sentBytes=sizeof(Output);
    void reset(){socket.close();readBytes=0;sentBytes=sizeof(Output);}
    bool receive(){
        readBytes+=socket.transfer(false,reinterpret_cast<char*>(&incoming)+readBytes,int(sizeof(Input))-readBytes);
        if(readBytes!=sizeof(Input))return false;
        readBytes=0;return true;
    }
    bool drain(){
        if(sentBytes!=sizeof(Output))sentBytes+=socket.transfer(true,reinterpret_cast<char*>(&outgoing)+sentBytes,int(sizeof(Output))-sentBytes);
        return sentBytes==sizeof(Output);
    }
    bool submit(const Output& next){
        if(!drain()||!socket)return false;
        outgoing=next;sentBytes=0;drain();return true;
    }
};
}

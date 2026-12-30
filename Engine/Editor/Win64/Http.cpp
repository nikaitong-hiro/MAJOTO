#include "Editor/Models.hpp"
#include <Windows.h>
#include <winhttp.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <chrono>
#include <string>
#include <stdexcept>
namespace ge::editor::ai {
namespace {
struct Handle {
    HINTERNET handle;
    explicit Handle(HINTERNET h):handle(h){if(!h) throw std::runtime_error("HTTP handle unavailable");}
    ~Handle(){WinHttpCloseHandle(handle);}
    Handle(const Handle&)=delete;
    operator HINTERNET() const{return handle;}
};
struct Apartment {
    Apartment(){winrt::init_apartment();}
    ~Apartment(){
        // This job can be the last MTA user. Release cached activation factories before teardown.
        winrt::clear_factory_cache();
        winrt::uninit_apartment();
    }
};
void check(BOOL ok){if(!ok) throw std::runtime_error("model connection failed");}
}
Result http(const Service& target,std::string_view input){
    Router validation;
    validation.route(Task::scene,target);
    const auto start=std::chrono::steady_clock::now();
    using namespace winrt::Windows::Data::Json;
    Apartment apartment;
    bool secure=target.url.starts_with("https:");
    auto address=target.url.substr(secure?8:7);
    auto slash=address.find('/');
    auto host=address.substr(0,slash);
    auto colon=host.find(':');
    auto port=colon==host.npos?(secure?443:80):std::stoi(host.substr(colon+1));
    auto domain=winrt::to_hstring(host.substr(0,colon)),path=winrt::to_hstring(address.substr(slash));
    Handle session(WinHttpOpen(L"MAJOTO-Editor/0.8",WINHTTP_ACCESS_TYPE_NO_PROXY,
                              WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
    check(WinHttpSetTimeouts(session,3500,5000,7000,30000));
    Handle connection(WinHttpConnect(session,domain.c_str(),INTERNET_PORT(port),0));
    Handle request(WinHttpOpenRequest(connection,L"POST",path.c_str(),nullptr,
        WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,secure?WINHTTP_FLAG_SECURE:0));
    DWORD disabled=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES|WINHTTP_DISABLE_AUTHENTICATION;
    check(WinHttpSetOption(request,WINHTTP_OPTION_DISABLE_FEATURE,&disabled,sizeof(disabled)));
    std::wstring headers=L"Content-Type: application/json; charset=utf-8\r\n";
    if(target.token!="-"){
        std::wstring token(4096,L'\0');
        DWORD count=GetEnvironmentVariableW(winrt::to_hstring(target.token).c_str(),token.data(),DWORD(token.size()));
        if(!count || count>=token.size()) throw std::runtime_error("credential unavailable");
        token.resize(count);
        for(auto c:token) if(c<=32 || c>126) throw std::runtime_error("credential format invalid");
        headers+=L"Authorization: Bearer "+token+L"\r\n";
    }
    JsonObject root;
    root.Insert(L"model",JsonValue::CreateStringValue(winrt::to_hstring(target.model)));
    auto content=JsonValue::CreateStringValue(winrt::to_hstring(input));
    if(target.protocol==Protocol::chat){
        JsonObject entry;entry.Insert(L"role",JsonValue::CreateStringValue(L"user"));entry.Insert(L"content",content);
        JsonArray entries;entries.Append(entry);
        root.Insert(L"messages",entries);
        root.Insert(L"stream",JsonValue::CreateBooleanValue(false));
    }else root.Insert(L"input",content);
    auto packet=winrt::to_string(root.Stringify());
    check(WinHttpSendRequest(request,headers.c_str(),DWORD(headers.size()),packet.data(),
        DWORD(packet.size()),DWORD(packet.size()),0));
    check(WinHttpReceiveResponse(request,nullptr));
    DWORD status=0,n=sizeof(status);
    check(WinHttpQueryHeaders(request,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,&status,&n,WINHTTP_NO_HEADER_INDEX));
    if(status!=200) throw std::runtime_error("model HTTP "+std::to_string(status));
    std::string reply;
    for(;;){
        char block[4096];
        check(WinHttpReadData(request,block,sizeof(block),&n));
        if(!n) break;
        reply.append(block,n);
        if(reply.size()>65536 || std::chrono::steady_clock::now()-start>std::chrono::seconds(45))
            throw std::runtime_error("model response exceeded bounds");
    }
    try{
        auto data=JsonObject::Parse(winrt::to_hstring(reply));
        auto message=target.protocol==Protocol::chat?
            data.GetNamedArray(L"choices").GetObjectAt(0).GetNamedObject(L"message").GetNamedString(L"content"):
            data.GetNamedString(L"output");
        if(!message.size() || message.size()>4096) throw std::invalid_argument("response size");
        return {winrt::to_string(message),std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()};
    }catch(...){throw std::runtime_error("unexpected model response");}
}
}

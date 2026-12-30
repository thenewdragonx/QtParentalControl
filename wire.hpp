#pragma once
#include <charconv>
#include <string_view>
#include <optional>
namespace wire {
constexpr std::size_t maxLine = 160;
inline bool hex64(std::string_view s) {
    if (s.size()!=64) return false;
    for(char c:s) if(!((c>='0'&&c<='9')||(c>='a'&&c<='f'))) return false;
    return true;
}
// Форматы приветствия и ответа сервера строго канонические.
inline std::optional<std::string_view> helloNonce(std::string_view line) {
    constexpr std::string_view prefix="QPC5 HELLO ";
    if(!line.starts_with(prefix)||line.size()!=prefix.size()+65||!line.ends_with('\n'))return {};
    auto nonce=line.substr(prefix.size(),64);
    if(!hex64(nonce))return {};
    return nonce;
}
struct Challenge { std::string_view nonce, tag; };
inline std::optional<Challenge> parseChallenge(std::string_view line) {
    constexpr std::string_view prefix="QPC5 CHALLENGE ";
    if(!line.starts_with(prefix)||line.size()!=prefix.size()+130||!line.ends_with('\n'))return {};
    auto nonce=line.substr(prefix.size(),64), tag=line.substr(prefix.size()+65,64);
    if(line[prefix.size()+64]!=' '||!hex64(nonce)||!hex64(tag))return {};
    return Challenge{nonce,tag};
}
struct Command { bool lock; int seconds; std::string_view body, tag; bool managed=false; };
inline bool scopeAllowed(bool managedCommand,bool managedEndpoint){return managedCommand==managedEndpoint;}
// LOCK/START для обычного режима; GAMELOCK/GAMESTART только для политики игр.
inline std::optional<Command> parse(std::string_view line) {
    if(line.size()>maxLine || !line.starts_with("QPC5 ") || !line.ends_with('\n')) return {};
    line.remove_suffix(1);
    auto end=line.rfind(' ');
    if(end==std::string_view::npos) return {};
    auto body=line.substr(0,end), tag=line.substr(end+1);
    if(!hex64(tag)) return {};
    if(body=="QPC5 LOCK 0") return Command{true,0,body,tag,false};
    if(body=="QPC5 GAMELOCK 0") return Command{true,0,body,tag,true};
    constexpr std::string_view normal="QPC5 START ",games="QPC5 GAMESTART ";
    const bool managed=body.starts_with(games);
    const auto prefix=managed?games:normal;
    if(!body.starts_with(prefix)) return {};
    auto n=body.substr(prefix.size());
    if(n.empty()||n.size()>5||n.front()=='0') return {};
    for(char c:n) if(c<'0'||c>'9') return {};
    int seconds=0;
    auto result=std::from_chars(n.data(),n.data()+n.size(),seconds);
    if(result.ec!=std::errc{}||result.ptr!=n.data()+n.size()||seconds<1||seconds>86400) return {};
    return Command{false,seconds,body,tag,managed};
}
}

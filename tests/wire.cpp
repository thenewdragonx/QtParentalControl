#include "../wire.hpp"
#include <cstdlib>
#include <iostream>
#include <random>
#include <string>
void check(bool v){if(!v)std::abort();}
int main(){
    const std::string tag(64,'a');
    const auto frame=[&](std::string body){return body+" "+tag+"\n";};
    for(int i=1;i<=86400;++i){
        auto f=frame("QPC5 START "+std::to_string(i));auto r=wire::parse(f);
        check(r&&!r->lock&&!r->managed&&r->seconds==i&&r->tag==tag);
        auto g=frame("QPC5 GAMESTART "+std::to_string(i));auto m=wire::parse(g);
        check(m&&!m->lock&&m->managed&&m->seconds==i&&m->tag==tag);
        check(wire::scopeAllowed(m->managed,true)&&!wire::scopeAllowed(m->managed,false));
        check(wire::scopeAllowed(r->managed,false)&&!wire::scopeAllowed(r->managed,true));
    }
    auto f=frame("QPC5 LOCK 0");auto r=wire::parse(f);check(r&&r->lock&&!r->managed&&r->seconds==0);
    auto g=frame("QPC5 GAMELOCK 0");auto m=wire::parse(g);check(m&&m->lock&&m->managed&&m->seconds==0);
    for(const auto *body:{"QPC5 GAMESTART 0","QPC5 GAMESTART 86401","QPC5 GAMESTART 01","QPC5 GAMELOCK 1","QPC5 GAMELOCK -0","QPC5 START 0","QPC5 START 86401","QPC5 START -1","QPC5 START +1","QPC5 START 01","QPC5 START 1 ","QPC5 START 1x","QPC5 LOCK 1","QPC5 LOCK -0","QPC4 START 5","QPC5 START ","QPC5 START 9999999999999999999999","QPC5  START 1","QPC5 START 1\r"}){
        check(!wire::parse(frame(body)));
    }
    for(std::size_t i=0;i<f.size();++i) check(!wire::parse(std::string_view(f).substr(0,i)));
    check(!wire::parse(f+f));
    check(!wire::parse(std::string(161,'a')));
    check(!wire::parse("QPC5 START 1 "+std::string(64,'A')+"\n"));
    check(!wire::parse("QPC5 START 1 "+std::string(64,'g')+"\n"));
    const std::string nonce(64,'b'), hn="QPC5 HELLO "+nonce+"\n";
    const std::string ch="QPC5 CHALLENGE "+nonce+" "+tag+"\n";
    check(wire::helloNonce(hn)==nonce);
    auto challenge=wire::parseChallenge(ch);
    check(challenge&&challenge->nonce==nonce&&challenge->tag==tag);
    for(std::size_t i=0;i<hn.size();++i)check(!wire::helloNonce(std::string_view(hn).substr(0,i)));
    for(std::size_t i=0;i<ch.size();++i)check(!wire::parseChallenge(std::string_view(ch).substr(0,i)));
    check(!wire::helloNonce(hn+hn));check(!wire::parseChallenge(ch+ch));
    check(!wire::helloNonce("QPC4 HELLO "+nonce+"\n"));
    check(!wire::parseChallenge("QPC5 CHALLENGE "+nonce+"x"+tag+"\n"));
    check(!wire::parseChallenge("QPC5 CHALLENGE "+nonce+" "+std::string(64,'A')+"\n"));
    // Детерминированные мутации; валидный результат обязан быть каноническим.
    std::mt19937 rng(420011);
    for(int i=0;i<32768;++i){
        auto mutated=frame("QPC5 START 7200");
        for(unsigned j=0,k=1+rng()%8;j<k;++j){
            auto p=rng()%mutated.size();mutated[p]=char(rng()%256);
        }
        if(auto v=wire::parse(mutated)){
            auto body=v->lock?(v->managed?"QPC5 GAMELOCK 0":"QPC5 LOCK 0"):
                std::string(v->managed?"QPC5 GAMESTART ":"QPC5 START ")+std::to_string(v->seconds);
            check(v->body==body&&wire::hex64(v->tag));
            check(mutated==body+" "+std::string(v->tag)+"\n");
        }
    }
    std::cout<<"172800 duration/scope combinations; 32768 deterministic mutations; PASS\n";
}

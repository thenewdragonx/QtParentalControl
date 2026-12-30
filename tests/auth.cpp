#include "../auth.hpp"
#include <iostream>
#include <cstdlib>
void check(bool v){if(!v)std::abort();}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    const QByteArray id="{6724beb4-a346-4497-b253-79b7f57126a8}";
    const QByteArray key(64,'a'),cn(64,'b'),sn(64,'c'),other(64,'d');
    const QByteArray body="QPC5 START 7200";
    const auto context=transcript(id,cn,sn);
    // Независимые фиксированные HMAC-SHA256 векторы.
    check(serverTag(key,context)=="e3b30931b2f1555c8e86a08a44a2fb2ea7ccadd3fe68c372a73163bc30c81dea");
    check(commandTag(key,context,body)=="72fc959c58d1556b18d15afabea15311df27213683f33f60c969927f09c468d7");
    check(responseTag(key,context,body)=="193ac52d257b25941f75427c397fcfb7f463f8495e1df11adebf4607ec3e0865");
    QByteArray received;
    check(validHello(hello(cn),received)&&received==cn);
    const auto serverFrame=challenge(key,id,cn,sn);
    check(validChallenge(serverFrame,key,id,cn,received)&&received==context);
    check(!validChallenge(serverFrame,key,id,other,received));
    check(!validChallenge(serverFrame,other,id,cn,received));
    check(!validChallenge(serverFrame,key,"other-device",cn,received));
    auto damaged=serverFrame;damaged[20]='a';
    check(!validChallenge(damaged,key,id,cn,received));
    bool lock=false;int seconds=0;
    auto frame=body+' '+commandTag(key,context,body)+'\n';
    check(validCommand(frame,key,context,lock,seconds)&&!lock&&seconds==7200);
    check(!validCommand(frame,key,transcript(id,cn,other),lock,seconds));
    check(!validCommand(frame,key,transcript(id,other,sn),lock,seconds));
    check(!validCommand(frame,key,transcript("other-device",cn,sn),lock,seconds));
    check(!validCommand(frame,other,context,lock,seconds));
    auto altered=frame;altered[12]='8';
    check(!validCommand(altered,key,context,lock,seconds));
    check(!validCommand(body+' '+responseTag(key,context,body)+'\n',key,context,lock,seconds));
    check(!validCommand(frame,key,{},lock,seconds));
    const QByteArray gameBody="QPC5 GAMESTART 7200";
    const auto gameFrame=gameBody+' '+commandTag(key,context,gameBody)+'\n';
    check(validCommand(gameFrame,key,context,lock,seconds)&&!lock&&seconds==7200);
    check(wire::parse(view(gameFrame))->managed);
    check(!validCommand(gameBody+' '+commandTag(key,context,body)+'\n',key,context,lock,seconds));
    check(!validCommand(body+' '+commandTag(key,context,gameBody)+'\n',key,context,lock,seconds));
    std::cout<<"HMAC vectors, authentication and replay/tampering rejection: PASS\n";
}

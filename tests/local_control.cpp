#include "../local_control.hpp"
#include <cstdlib>
#include <iostream>
using namespace qpc;
#define CHECK(x) do{if(!(x)){std::cerr<<"failed: "<<#x<<'\n';std::abort();}}while(false)
int main(){
    const std::pair<std::string_view,LocalCommand> cases[]={
        {"STATUS\n",LocalCommand::Status},{"PAIR\n",LocalCommand::Pair},
        {"STOP\n",LocalCommand::Stop},{"ROTATE\n",LocalCommand::Rotate},
        {"MODE SESSION\n",LocalCommand::ModeSession},{"MODE SCREEN\n",LocalCommand::ModeScreen}
    };
    for(auto [s,c]:cases){
        for(std::size_t split=0;split<s.size();++split){
            LocalRequestFrame frame;
            CHECK(frame.append(s.substr(0,split))==LocalResult::Incomplete);
            CHECK(!frame.command());
            CHECK(frame.append(s.substr(split))==LocalResult::Complete);
            CHECK(frame.command()==c);
            CHECK(frame.append("X")==LocalResult::Invalid);
            CHECK(!frame.command());
        }
    }
    for(std::string_view s:{"STATUS\r\n","STATUS\nPAIR\n","PAIR \n","LOCK\n","QPC5 HELLO\n","\n","Status\n","xSTATUS\n","MODE SCREEN 1\n","MODE  SCREEN\n","MODE SCREEN\nSTOP\n","MODE SCREEN\r\n"}){
        LocalRequestFrame frame;CHECK(frame.append(s)==LocalResult::Invalid);CHECK(!frame.command());
    }
    LocalRequestFrame oversized;CHECK(oversized.append(std::string(maxLocalCommand,'X'))==LocalResult::Incomplete);
    CHECK(oversized.append("\n")==LocalResult::Invalid);
    LocalRequestFrame nul;CHECK(nul.append(std::string_view("PAIR\0\n",6))==LocalResult::Invalid);
    std::cout<<"local_control: OK\n";
}

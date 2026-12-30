#pragma once
#include <string_view>
#include <string>
#include <optional>
namespace qpc {
// Private same-app IPC only. It is NOT a QPC5 extension or TCP listener.
enum class LocalCommand {Status,Pair,Stop,Rotate,ModeSession,ModeScreen};
enum class LocalResult {Incomplete,Complete,Invalid};
inline constexpr std::size_t maxLocalCommand=16;
inline constexpr std::size_t maxLocalReply=4096;
class LocalRequestFrame {
    std::string buffer_;
    std::optional<LocalCommand> command_;
    LocalResult status_=LocalResult::Incomplete;
public:
    LocalResult append(std::string_view chunk){
        if(status_!=LocalResult::Incomplete)return status_=LocalResult::Invalid;
        if(chunk.size()>maxLocalCommand-buffer_.size())return status_=LocalResult::Invalid;
        buffer_.append(chunk);
        auto line=std::string_view(buffer_);
        const auto nl=line.find('\n');
        if(nl==std::string_view::npos)return status_;
        if(nl!=line.size()-1)return status_=LocalResult::Invalid;
        if(line=="STATUS\n")command_=LocalCommand::Status;
        else if(line=="PAIR\n")command_=LocalCommand::Pair;
        else if(line=="STOP\n")command_=LocalCommand::Stop;
        else if(line=="ROTATE\n")command_=LocalCommand::Rotate;
        else if(line=="MODE SESSION\n")command_=LocalCommand::ModeSession;
        else if(line=="MODE SCREEN\n")command_=LocalCommand::ModeScreen;
        else return status_=LocalResult::Invalid;
        return status_=LocalResult::Complete;
    }
    std::optional<LocalCommand> command()const{return status_==LocalResult::Complete?command_:std::nullopt;}
};
}

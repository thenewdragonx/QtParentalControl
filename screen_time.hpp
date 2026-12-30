#pragma once
#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string_view>

namespace qpc {
enum class ClockMode { Session, ActiveScreen };
inline bool validClockMode(ClockMode m){return m==ClockMode::Session||m==ClockMode::ActiveScreen;}
enum class ScreenPresence { Unknown=0, Inactive=1, Active=2 };
enum class ScreenStatus { Unknown, Paused, Counting };
struct ScreenSample {
    std::int64_t bootMs=0, generation=0;
    ScreenPresence presence=ScreenPresence::Unknown;
};
inline bool validScreenSample(const ScreenSample& s){
    return s.bootMs>=0&&s.generation>0&&(s.presence==ScreenPresence::Unknown
        ||s.presence==ScreenPresence::Inactive||s.presence==ScreenPresence::Active);
}
// JNI record: elapsedRealtime milliseconds, transition generation, presence.
// Canonical bounded ASCII; malformed/unavailable is not evidence of screen use.
inline std::optional<ScreenSample> parseScreenSample(std::string_view text){
    if(text.empty()||text.size()>48)return {};
    std::array<std::int64_t,3> fields{};
    for(std::size_t i=0;i<fields.size();++i){
        const auto end=text.find(' ');
        if((i<2&&end==std::string_view::npos)||(i==2&&end!=std::string_view::npos))return {};
        auto token=text.substr(0,end);
        if(token.empty()||(token.size()>1&&token.front()=='0'))return {};
        for(char c:token)if(c<'0'||c>'9')return {};
        const auto r=std::from_chars(token.data(),token.data()+token.size(),fields[i]);
        if(r.ec!=std::errc{}||r.ptr!=token.data()+token.size())return {};
        if(i<2)text.remove_prefix(end+1);
    }
    if(fields[2]>2)return {};
    ScreenSample sample{fields[0],fields[1],static_cast<ScreenPresence>(fields[2])};
    return validScreenSample(sample)?std::optional<ScreenSample>{sample}:std::nullopt;
}
// Shared immutable absent sample for defaulted arguments: no temporary
// optional storage at every desktop tick.
inline constexpr std::optional<ScreenSample> noScreenSample{};
inline constexpr std::int64_t maxScreenGapMs=2000;
class ActiveScreenMeter {
    std::optional<ScreenSample> previous_;
    ScreenStatus status_=ScreenStatus::Unknown;
public:
    void reset(){previous_.reset();status_=ScreenStatus::Unknown;}
    ScreenStatus status()const{return status_;}
    // A 500 ms polling interval is expected. We never infer usage across
    // a transition, missing sample, reboot/rollback or >2 seconds of silence.
    std::int64_t observe(const std::optional<ScreenSample>& current){
        if(!current||!validScreenSample(*current)){reset();return 0;}
        auto old=previous_;previous_=current;
        if(current->presence==ScreenPresence::Inactive){status_=ScreenStatus::Paused;return 0;}
        status_=ScreenStatus::Unknown;
        if(current->presence!=ScreenPresence::Active||!old
            ||old->presence!=ScreenPresence::Active||old->generation!=current->generation
            ||current->bootMs<old->bootMs)return 0;
        const auto gap=current->bootMs-old->bootMs;
        if(gap>maxScreenGapMs)return 0;
        status_=ScreenStatus::Counting;return gap;
    }
};
}

#pragma once
#include "WebCookieHash.hpp"
#include <array>
#include <optional>
#include <chrono>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#ifdef _MSC_VER
#pragma comment(lib,"bcrypt.lib")
#endif
#else
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace ocu_web {
using View=std::string_view;
using Clock=std::chrono::steady_clock;
using Key=std::array<uint8_t,28>;

inline bool validUuid(View s) {
    if(s.size()!=36) return false;
    for(size_t i=0;i<36;i++) {
        const char c=s[i];
        if(i==8||i==13||i==18||i==23) { if(c!='-') return false; }
        else if(!(c>='0'&&c<='9')&&!(c>='a'&&c<='f')&&!(c>='A'&&c<='F')) return false;
    }
    return true;
}
inline bool entropy(uint8_t (&buf)[16]) {
#ifdef _WIN32
    return BCryptGenRandom(nullptr,buf,sizeof buf,BCRYPT_USE_SYSTEM_PREFERRED_RNG)==0;
#else
    int fd=::open("/dev/urandom",O_RDONLY|O_CLOEXEC);
    if(fd<0) return false;
    size_t readBytes=0;
    while(readBytes<sizeof buf) {
        auto n=::read(fd,buf+readBytes,sizeof buf-readBytes);
        if(n<0 && errno==EINTR) continue;
        if(n<=0) break;
        readBytes+=size_t(n);
    }
    ::close(fd);
    return readBytes==sizeof buf;
#endif
}
// Non-copyable, fixed storage, including the terminating NUL.
struct Secret {
    char value[37]{};
    Secret()=default;
    Secret(const Secret&)=delete;
    Secret& operator=(const Secret&)=delete;
    void clear(){detail::wipe(value,sizeof value);}
    ~Secret(){clear();}
    const char* c_str()const{return value;}
    bool generate() {
        uint8_t bytes[16]{};
        if(!entropy(bytes)){detail::wipe(bytes,sizeof bytes);return false;}
        bytes[6]=(bytes[6]&15)|64;
        bytes[8]=(bytes[8]&63)|128;
        unsigned pos=0;
        constexpr char hex[]="0123456789abcdef";
        for(unsigned i=0;i<16;++i){
            if(i==4||i==6||i==8||i==10)value[pos++]='-';
            value[pos++]=hex[bytes[i]>>4];value[pos++]=hex[bytes[i]&15];
        }
        detail::wipe(bytes,sizeof bytes);
        return true;
    }
};

class WebSessionManager {
public:
    // Split the digest. Only its first 28 bytes index the table. The other
    // 36 mask the private UUID at rest. This is memory hygiene, not a TEE.
    struct Digest {
        uint8_t bytes[64]{};
        bool valid;
        explicit Digest(View token):valid(validUuid(token)){
            if(valid)detail::digestUuid(token.data(),bytes);
        }
        Digest(const Digest&)=delete;
        Digest& operator=(const Digest&)=delete;
        Key key() const {Key k{};std::memcpy(k.data(),bytes,k.size());return k;}
        ~Digest(){detail::wipe(bytes,sizeof bytes);}
    };
private:
    struct Entry {
        uint8_t masked[36]{};
        Clock::time_point expires;
        bool pending;
        // A pre-login cookie can revoke its successor if logout crossed the
        // Set-Cookie response. It can never authenticate or start another job.
        std::optional<Key> related;
        Entry(const Digest& d,View sdk,bool initial,Clock::time_point end)
            : expires(end),pending(initial) {
            for(unsigned i=0;i<36;++i)masked[i]=uint8_t(sdk[i])^d.bytes[i+28];
        }
        ~Entry(){detail::wipe(masked,sizeof masked);}
        void open(const Digest& d,Secret& sdk)const {
            for(unsigned i=0;i<36;++i)sdk.value[i]=char(masked[i]^d.bytes[i+28]);
        }
    };
    struct Job {Key owner;std::string pid;Clock::time_point expires;bool busy=false;};
    std::mutex mutex_;
    std::map<Key,Entry> entries_;
    std::map<std::string,Job> jobs_;
    void drop(const Key& key) {
        auto found=entries_.find(key);
        if(found!=entries_.end()&&found->second.related) {
            const Key other=*found->second.related;
            entries_.erase(other);
            for(auto j=jobs_.begin();j!=jobs_.end();)
                if(j->second.owner==other)j=jobs_.erase(j);else ++j;
        }
        entries_.erase(key);
        for(auto j=jobs_.begin();j!=jobs_.end();)
            if(j->second.owner==key)j=jobs_.erase(j);else ++j;
    }
    void sweep(Clock::time_point now) {
        for(auto it=entries_.begin();it!=entries_.end();)
            if(it->second.expires<=now)it=entries_.erase(it);else ++it;
        for(auto j=jobs_.begin();j!=jobs_.end();)
            if(j->second.expires<=now||!entries_.count(j->second.owner))j=jobs_.erase(j);else ++j;
    }
public:
    // The global mutex protects only the maps. No SDK call or network I/O under it.
    void cleanup() {std::lock_guard<std::mutex> g(mutex_);sweep(Clock::now());}
    void reset() {std::lock_guard<std::mutex> g(mutex_);entries_.clear();jobs_.clear();}
    bool resolve(View token,Secret& out,bool logout=false) {
        out.clear();
        if(!validUuid(token))return false;
        Digest d(token);
        std::lock_guard<std::mutex> g(mutex_);
        auto it=entries_.find(d.key());
        if(it==entries_.end()||(!logout&&it->second.pending))return false;
        if(it->second.expires<=Clock::now()){sweep(Clock::now());return false;}
        it->second.open(d,out);
        if(logout)drop(d.key());
        return true;
    }
    bool bind(View token,View sdk,const std::string& pid,const std::string& nonce,bool initial) {
        if(!validUuid(token)||!validUuid(sdk)||token==sdk||nonce.empty()||pid.empty())return false;
        Digest d(token);
        return bindDigest(d,sdk,pid,nonce,initial);
    }
    bool bindDigest(const Digest& d,View sdk,const std::string& pid,const std::string& nonce,bool initial) {
        if(!d.valid||!validUuid(sdk)||nonce.empty()||pid.empty())return false;
        std::lock_guard<std::mutex> g(mutex_);
        auto now=Clock::now();sweep(now);
        if(jobs_.size()>=4096||jobs_.count(nonce))return false;
        const auto end=now+std::chrono::seconds(120);
        if(initial) {
            if(entries_.size()>=4096||!entries_.try_emplace(d.key(),d,sdk,true,end).second)return false;
        } else {
            auto it=entries_.find(d.key());
            if(it==entries_.end()||it->second.pending)return false;
            Secret check;
            it->second.open(d,check);
            if(sdk!=check.c_str())return false;
        }
        jobs_.emplace(nonce,Job{d.key(),pid,end,false});
        return true;
    }
    // Called only for a nonce just returned by Core_Admin_SaveWhitelist.
    bool trackWhitelist(const Digest& d,const std::string& nonce) {
        if(!d.valid||nonce.empty())return false;
        std::lock_guard<std::mutex> g(mutex_);
        auto now=Clock::now();sweep(now);
        auto it=entries_.find(d.key());
        if(it==entries_.end()||it->second.pending||jobs_.size()>=4096)return false;
        return jobs_.emplace(nonce,Job{d.key(),"whitelist",now+std::chrono::seconds(120),false}).second;
    }
    enum class State { Missing, Busy, Initial, Active };
    State begin(View token,const std::string& pid,const std::string& nonce,bool initial) {
        if(!validUuid(token))return State::Missing;
        Digest d(token);
        std::lock_guard<std::mutex> g(mutex_);
        auto it=entries_.find(d.key());auto j=jobs_.find(nonce);
        auto now=Clock::now();
        if(it==entries_.end()||it->second.pending!=initial||it->second.expires<=now||
           j==jobs_.end()||j->second.owner!=d.key()||j->second.pid!=pid||j->second.expires<=now)
            return State::Missing;
        if(j->second.busy)return State::Busy;
        j->second.busy=true;
        return initial?State::Initial:State::Active;
    }
    // A logout or expiry during the SDK call prevents publication of the result.
    bool finish(View token,const std::string& nonce,bool terminal,bool persist,Secret& issued) {
        if(!validUuid(token))return false;
        Digest d(token);
        return finishDigest(d,nonce,terminal,persist,issued);
    }
    bool finishDigest(const Digest& d,const std::string& nonce,bool terminal,bool persist,Secret& issued) {
        if(!d.valid)return false;
        std::lock_guard<std::mutex> g(mutex_);
        auto j=jobs_.find(nonce);auto it=entries_.find(d.key());
        auto now=Clock::now();
        if(j==jobs_.end()||j->second.owner!=d.key()||!j->second.busy||
           it==entries_.end()||it->second.expires<=now||j->second.expires<=now)return false;
        if(!terminal){j->second.busy=false;return true;}
        jobs_.erase(j);
        if(!it->second.pending)return true;
        if(!persist){entries_.erase(it);return true;}
        if(!issued.generate())return false;
        Digest fresh(issued.value);
        Secret sdk;
        it->second.open(d,sdk);
        if(View(issued.value)==sdk.value)return false;
        auto active=entries_.try_emplace(fresh.key(),fresh,View(sdk.value),false,now+std::chrono::hours(1));
        sdk.clear();
        if(!active.second)return false;
        it->second.related=fresh.key();
        active.first->second.related=d.key();
        return true;
    }
};
inline WebSessionManager sessions;
}

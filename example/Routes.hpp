#pragma once

// =============================================================================
//  Routes.hpp — HTTP API layer  (On-Chain Unlock 2.0.0)
//
//  Dependencies: CoreSDK.h, httplib.h, json.hpp, QrGenerator.h
//  ZERO access to Core internals — only the public SDK API is used.
//
//  WHAT THIS FILE DOES:
//    - Exposes all SDK endpoints: /api/hw/*, /api/admin/*, /api/logout
//    - Provides SecureApi() to guard routes by minimum role
//    - Registers HTML page handlers injected by main.cpp (ExtraRouteEntry)
//
//  WHAT THIS FILE DOES NOT DO:
//    - Does not generate HTML (templates live in login.h / whitelist.h)
//    - Does not access Core internals (.so boundary is respected)
//    - Keeps only volatile HTTP bindings. Authorization remains in CoreSDK.
//
//  OPEN vs PROTECTED ENDPOINTS:
//    Most /api/admin/* endpoints require an active ADMIN session (opaque browser cookie).
//    Intentionally open (no auth required):
//      GET  /api/admin/nft/info      — token exists + owner (pre-provisioning)
//      GET  /api/admin/device/label  — device label for wallet SID display
//
//  ROUTE OPEN/CLOSE:
//    POST /api/admin/route/mode stages NORMAL (0), OPEN (1) or LOCKED (2) for signing.
//    Requires allow_open=true in Core_RegisterRoute. Always requires a
//    valid_until timestamp — routes cannot be left open indefinitely.
//
//  WHITELIST SIGNING (v1.3.0):
//    POST /api/admin/whitelist/save  — avvia sessione ocu:10 (firma admin)
//    GET  /api/admin/whitelist/dirty — provvisoria != attiva?
//    add/remove modificano la PROVVISORIA; save la firma e la attiva.
//
//  SID FLOW:
//    GET  /api/hw/start  → Core_StartWeb()  → returns SID + nonce
//    GET  /api/hw/status → Core_Poll()   → verifies signature + NFT, fires relay
//    The SID is used by the caller to build QR / NFC / BLE payload.
// =============================================================================

#include <algorithm>
#include "httplib.h"
#ifndef OCU_HTTP_BUFFER_WIPE
#error "OCU: use the matching parent/httplib.h from the cumulative update"
#endif
#include "json.hpp"
#include "CoreSDK.h"
#include "QrGenerator.h"
#include <functional>
#include <string>
#include <vector>
#include <cstddef>
// -----------------------------------------------------------------------------
//  ExtraRouteEntry
//
//  Used by main.cpp to inject HTML page handlers into the server.
//  Declare one entry per page — SDK routes are registered by SetupRoutes().
//
//  Fields:
//    method   — "GET" or "POST"
//    path     — e.g. "/relay", "/accesscontrol", "/setting"
//    minRole  — minimum role: CORE_ROLE_NONE / GUEST / ADMIN
//    handler  — function that writes the HTTP response
// -----------------------------------------------------------------------------
struct ExtraRouteEntry {
    std::string method;
    std::string path;
    CoreRole    minRole;
    std::function<void(const httplib::Request&, httplib::Response&)> handler;
};
inline void SecureZero(void* ptr, size_t len) {
    if (!ptr || len == 0) return;
    volatile unsigned char* p = static_cast<volatile unsigned char*>(ptr);
    while (len--) {
        *p++ = 0;
    }
}
// -----------------------------------------------------------------------------
struct CoreReplyScope {
    ~CoreReplyScope(){Core_ClearThreadBuffers();}
};
struct WipeText {
    std::string& value;
    ~WipeText(){SecureZero(value.data(),value.size());}
};
struct WebCookie {
    char value[CORE_COOKIE_BYTES]{};
    ~WebCookie(){SecureZero(value,sizeof value);}
};
#include "WebSessionManager.hpp"
namespace ocu_web {
// Views borrow the original HTTP header. Never mutate httplib's const request.
template<class F> inline void eachCookie(const httplib::Request& req,F visit) {
    auto range=req.headers.equal_range("Cookie");
    for(auto h=range.first;h!=range.second;++h) {
        View rest=h->second;
        while(!rest.empty()) {
            auto pos=rest.find(';');
            View part=rest.substr(0,pos);
            auto first=part.find_first_not_of(" \t");
            if(first!=View::npos) {
                part.remove_prefix(first);
                auto eq=part.find('=');
                if(eq!=View::npos)visit(part.substr(0,eq),part.substr(eq+1));
            }
            if(pos==View::npos)break;
            rest.remove_prefix(pos+1);
        }
    }
}
inline View cookie(const httplib::Request& req,View name="session_uuid") {
    View token;unsigned count=0;
    eachCookie(req,[&](View k,View v){if(k==name){token=v;++count;}});
    return count==1&&validUuid(token)?token:View{};
}
inline void setCookie(httplib::Response& res,const std::string& name,View token,bool secure) {
    std::string header;WipeText wipe{header};
    header.reserve(name.size()+150);
    header.append(name).append("=");
    if(!token.empty())header.append(token.data(),token.size());
    const bool active=name=="session_uuid";
    header.append(active?"; Path=/":"; Path=/api/");
    header.append("; HttpOnly; SameSite=Lax; Max-Age=");
    header.append(token.empty()?"0":active?"3600":"120");
    if(secure)header.append("; Secure");
    res.set_header("Set-Cookie",header);
}
inline std::string pendingName(View nonce) {
    if(nonce.empty()||nonce.size()>64||nonce.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=View::npos)return {};
    return "ocu_q_"+std::string(nonce);
}
inline void denied(httplib::Response& res) {
    res.status=200;
    res.set_content(R"({"status":"expired"})","application/json");
}
inline void unavailable(httplib::Response& res) {
    res.status=503;
    res.set_content(R"({"status":"session_error"})","application/json");
}
inline void start(const httplib::Request& req,httplib::Response& res,bool secure) {
    const std::string pid=req.matches[1];
    const View token=cookie(req);
    Secret current;
    sessions.resolve(token,current);
    const WebSessionManager::Digest binding(token);
    httplib::detail::ocu_forget_cookie(req.headers);
    WebCookie next;
    CoreReplyScope clear;
    res.set_header("Cache-Control","no-store");
    CoreResult r=Core_StartWeb(pid.c_str(),current.value,next.value,sizeof next.value);
    const bool reused=current.value[0]&&std::strcmp(current.value,next.value)==0;
    current.clear();
    if(next.value[0]) {
        auto body=nlohmann::json::parse(r.json_payload);
        auto nonce=body.value("nonce","");WipeText wipe{nonce};
        Secret fresh;
        // Pending starts can have distinct private IDs until Core authenticates
        // a wallet. A temporary HttpOnly cookie per challenge avoids tab races.
        if(!reused) {
            auto name=pendingName(nonce);
            if(name.empty()||!fresh.generate()||!sessions.bind(fresh.value,next.value,pid,nonce,true)) {
                Core_Logout(next.value);unavailable(res);return;
            }
            SecureZero(next.value,sizeof next.value);
            setCookie(res,name,fresh.value,secure);
            fresh.clear();
        } else if(!sessions.bindDigest(binding,next.value,pid,nonce,false)) {
            unavailable(res);return;
        }
        SecureZero(next.value,sizeof next.value);
    }
    res.status=r.http_code;
    res.set_content(r.json_payload,"application/json");
}
template<class F> inline void complete(const httplib::Request& req,httplib::Response& res,
        const std::string& pid,const std::string& nonce,bool secure,F call) {
    using State=WebSessionManager::State;
    const auto name=pendingName(nonce);
    auto token=cookie(req);
    auto state=sessions.begin(token,pid,nonce,false);
    if(state==State::Missing&&!name.empty()) {
        token=cookie(req,name);
        state=sessions.begin(token,pid,nonce,true);
    }
    const WebSessionManager::Digest binding(token);
    httplib::detail::ocu_forget_cookie(req.headers);
    if(state==State::Missing){denied(res);return;}
    if(state==State::Busy){
        res.status=200;res.set_content(R"({"status":"pending"})","application/json");return;
    }
    Secret issued;
    try {
        CoreResult r=call();
        auto body=nlohmann::json::parse(r.json_payload);
        auto status=body.value("status","");
        const bool ok=r.http_code==200&&status=="verified";
        const bool terminal=ok||status=="expired"||status=="session_revoked"||
            status=="session_not_found"||status=="whitelist_saved"||status=="whitelist_rejected"||
            status=="invalid_signature"||status=="nft_rejected"||status=="guest_blocked_no_list"||
            status=="rejected"||status=="security_error";
        const bool persist=ok&&body.contains("target_url");
        if(!sessions.finishDigest(binding,nonce,terminal,persist,issued)){denied(res);return;}
        if(state==State::Initial&&terminal) {
            setCookie(res,name,{},secure);
            if(persist)setCookie(res,"session_uuid",issued.value,secure);
            issued.clear();
        }
        res.status=r.http_code;
        res.set_content(r.json_payload,"application/json");
    } catch(...) {
        sessions.finishDigest(binding,nonce,false,false,issued);
        unavailable(res);
    }
}
inline void logout(const httplib::Request& req,httplib::Response& res,bool secure) {
    CoreReplyScope clear;
    eachCookie(req,[&](View k,View v){
        const bool pending=k.size()>6&&k.substr(0,6)=="ocu_q_"&&pendingName(k.substr(6))==k;
        if(!pending&&k!="session_uuid")return;
        Secret sdk;
        if(sessions.resolve(v,sdk,true))Core_Logout(sdk.value);
        sdk.clear();
        if(pending)setCookie(res,std::string(k),{},secure);
    });
    httplib::detail::ocu_forget_cookie(req.headers);
    setCookie(res,"session_uuid",{},secure);
    res.set_header("Cache-Control","no-store");
    res.set_content(R"({"status":"logged_out"})","application/json");
}
} // namespace ocu_web

// SDK arguments are wiped on scope exit, including exception paths.
struct PrivateSession : ocu_web::Secret {
    explicit PrivateSession(const httplib::Request& req,bool consume=true) {
        ocu_web::sessions.resolve(ocu_web::cookie(req),*this);
        if(consume)httplib::detail::ocu_forget_cookie(req.headers);
    }
};
inline bool validPinText(const std::string& value) {
    return value.size()>=4&&value.size()<=8&&value.find_first_not_of("0123456789")==std::string::npos;
}
//  SecureApi — registers an HTTP route protected by minimum role
//
//  minRole:
//    CORE_ROLE_NONE  → open to everyone (Identification)
//    CORE_ROLE_GUEST → requires a verified GUEST or ADMIN session
//    CORE_ROLE_ADMIN → requires a verified ADMIN session
// -----------------------------------------------------------------------------
inline void SecureApi(httplib::Server& svr,
                      const std::string& path,
                      const std::string& method,
                      CoreRole minRole,
                      std::function<void(const httplib::Request&, httplib::Response&)> handler)
{
    auto wrapper = [minRole, handler](const httplib::Request& req, httplib::Response& res) {
        res.set_header("Cache-Control","no-store");
        res.set_header("Referrer-Policy","no-referrer");
        CoreRole userRole=CORE_ROLE_UNKNOWN;
        if(minRole!=CORE_ROLE_NONE) {
            userRole=Core_GetRole(PrivateSession(req,false).c_str());
        }
        bool ok =
            (minRole == CORE_ROLE_NONE) ||
            (minRole == CORE_ROLE_GUEST && userRole >= CORE_ROLE_GUEST) ||
            (minRole == CORE_ROLE_ADMIN && userRole == CORE_ROLE_ADMIN);

        if (!ok) {
            res.status = 403;
            res.set_content(R"({"status":"forbidden"})", "application/json");
            return;
        }
        
        // 4. Passa l'esecuzione alla rotta effettiva
        handler(req, res);
    };

    if      (method == "GET")  svr.Get (path, wrapper);
    else if (method == "POST") svr.Post(path, wrapper);
}

// Keep backend selection behind the normal private session lookup.
// A custom header forces a browser preflight for cross-origin requests.
inline void RegisterHardwareSecurity(httplib::Server& svr,bool secureCookie=false){
    auto mount=[&](const char* path,bool enable,bool recover=false){
        SecureApi(svr,path,"POST",CORE_ROLE_ADMIN,
          [enable,recover,secureCookie](const httplib::Request& req,httplib::Response& res){
            CoreReplyScope clearReply;
            PrivateSession session(req);
            const auto site=req.get_header_value("Sec-Fetch-Site");
            if(req.get_header_value_count("X-OCU-Action")!=1||
               req.get_header_value("X-OCU-Action")!="security"||
               (!site.empty()&&site!="same-origin")){
                res.status=403;
                res.set_content(R"({"status":"forbidden"})","application/json");
                return;
            }
            if(recover&&(req.get_header_value_count("X-OCU-Confirm")!=1||
                req.get_header_value("X-OCU-Confirm")!="RESET-OCU")){
                res.status=400;
                res.set_content(R"({"status":"confirmation_required"})","application/json");
                return;
            }
            const CoreResult result=recover?Core_Admin_RecoverHardwareSecurity(session.c_str()):enable?
                Core_Admin_EnableHardwareSecurity(session.c_str()):
                Core_Admin_DisableHardwareSecurity(session.c_str());
            if(recover&&result.json_payload&&(result.http_code==200||
               std::string_view(result.json_payload).find("recovery_failed_restart_required")!=std::string_view::npos)){
                ocu_web::sessions.reset();
                ocu_web::setCookie(res,"session_uuid",{},secureCookie);
                ocu_web::eachCookie(req,[&](ocu_web::View k,ocu_web::View){
                    if(k.size()>6&&k.substr(0,6)=="ocu_q_"&&ocu_web::pendingName(k.substr(6))==k)
                        ocu_web::setCookie(res,std::string(k),{},secureCookie);
                });
            }
            res.status=result.json_payload?result.http_code:500;
            res.set_content(result.json_payload?result.json_payload:R"({"status":"backend_error"})","application/json");
          });
    };
    mount("/api/admin/security/hardware/enable",true);
    mount("/api/admin/security/hardware/disable",false);
    mount("/api/admin/security/hardware/recover",false,true);
}

// -----------------------------------------------------------------------------
//  SetupRoutes — registers all routes on the httplib server
//
//  Fixed registration order:
//    1. CORS preflight
//    2. SDK hardware API  (/api/hw/*)
//    3. SDK admin API     (/api/admin/*)
//    4. /api/logout
//    5. HTML pages        (extraRoutes from main.cpp)
// -----------------------------------------------------------------------------
inline void SetupRoutes(httplib::Server& svr,
                        const std::vector<ExtraRouteEntry>& extraRoutes = {},bool secureCookie=false)
{
    // =========================================================================
    // 1. Same-origin UI
    // =========================================================================
    // Same-origin demo. Do not reflect arbitrary Origin with credentials.
    // =========================================================================
    // 2. API SDK HARDWARE
    // =========================================================================

    // GET /api/hw/start/<pid>
    // Starts an authentication session for <pid>.
    svr.Get(R"(/api/hw/start/(\w+))", [secureCookie](const httplib::Request& req,httplib::Response& res) {
        ocu_web::start(req,res,secureCookie);
    });

    // GET /api/hw/status?pid=<pid>&n=<nonce>
    // Session status polling. Core verifies signature + NFT/whitelist
    // and fires the relay internally if verified.
    // Risposta: { status, target_url, role, remaining }
    svr.Get("/api/hw/status", [secureCookie](const httplib::Request& req, httplib::Response& res) {
        std::string pid   = req.get_param_value("pid");
        std::string nonce = req.get_param_value("n");WipeText cleanNonce{nonce};
        if (nonce.empty()) {
            res.status = 200;
            res.set_content(R"({"status":"expired"})", "application/json");
            return;
        }
        CoreReplyScope clearReply;
        res.set_header("Cache-Control","no-store");
        ocu_web::complete(req,res,pid,nonce,secureCookie,[&]{
            return Core_Poll(pid.c_str(),nonce.c_str());
        });
    });

    // GET /api/hw/sid?n=<nonce>
    // Retrieves SID and nonce of an active session.
    // Used for QR refresh, new NFC write, etc.
    svr.Get("/api/hw/sid", [](const httplib::Request& req, httplib::Response& res) {
        std::string nonce = req.get_param_value("n");WipeText cleanNonce{nonce};
        CoreReplyScope clearReply;
        res.set_header("Cache-Control","no-store");
        CoreResult r = Core_GetSessionPayload(nonce.c_str());
        res.status = r.http_code;
        res.set_content(r.json_payload, "application/json");
    });

    // GET /api/hw/qr?n=<nonce>
    // Generates a QR code image from the session SID (PNG).
    svr.Get("/api/hw/qr", [](const httplib::Request& req, httplib::Response& res) {
        std::string nonce = req.get_param_value("n");WipeText cleanNonce{nonce};
        if (nonce.empty()) { res.status = 400; return; }

        CoreReplyScope clearReply;
        res.set_header("Cache-Control","no-store");
        CoreResult p = Core_GetSessionPayload(nonce.c_str());
        if (p.http_code != 200) { res.status = 404; return; }

        auto j = nlohmann::json::parse(p.json_payload);
        if(!j.contains("sid")||!j["sid"].is_string()){res.status=404;return;}
        auto& sid=j.at("sid").get_ref<std::string&>();WipeText cleanSid{sid};
        if (sid.empty() || sid == "00000000") { res.status = 404; return; }

        std::string qr = QrGenerator::Generate(sid);WipeText cleanQr{qr};
        if (qr.empty()) { res.status = 500; return; }
        res.set_content(qr, "image/png");
    });

    // POST /api/hw/emergency-unlock
    // Offline access via local PIN. Only when gateway is unreachable.
    // Body JSON: { "pin": "1234", "pid": "relay" }
    // Nonce as query param: ?n=<nonce>
    svr.Post("/api/hw/emergency-unlock", [secureCookie](const httplib::Request& req, httplib::Response& res) {
        try {
            std::string nonce = req.get_param_value("n");WipeText cleanNonce{nonce};
            auto j = nlohmann::json::parse(req.body);
            auto& pin=j.at("pin").get_ref<std::string&>();
            WipeText cleanPin{pin};
            if(!validPinText(pin)){res.status=400;res.set_content(R"({"status":"invalid_pin_format"})","application/json");return;}
            std::string pid=j.value("pid","");
            if (nonce.empty()) nonce = j.value("nonce", "");
            if (nonce.empty()) {
                res.status = 401;
                res.set_content(R"({"status":"expired"})", "application/json");
                return;
            }
            CoreReplyScope clearReply;
            res.set_header("Cache-Control","no-store");
            ocu_web::complete(req,res,pid,nonce,secureCookie,[&]{
                auto result=Core_Emergency(nonce.c_str(),pin.c_str(),pid.c_str());
                SecureZero(pin.data(),pin.size());
                return result;
            });
        } catch (...) { res.status = 400; }
    });

    // =========================================================================
    // 3. API SDK ADMIN  (tutte protette da CORE_ROLE_ADMIN)
    // =========================================================================

    // GET /api/admin/whitelist/pending
    // Last 10 addresses that attempted access without authorization.
    SecureApi(svr, "/api/admin/whitelist/pending", "GET", CORE_ROLE_ADMIN,
        [](const httplib::Request& req, httplib::Response& res) {
            CoreReplyScope clearReply;
            res.set_header("Cache-Control","no-store");
            PrivateSession uuid(req);
            CoreResult r = Core_Admin_GetPending(uuid.c_str());
            res.status = r.http_code;
            if (r.http_code != 200) { res.set_content("[]", "application/json"); return; }
            auto pending = nlohmann::json::parse(r.json_payload).at("list");
            // Direct adds leave the SDK pending queue unchanged. Hide entries
            // already in the current draft so a second approval cannot reset them.
            if (!pending.empty()) {
                auto current = Core_Admin_GetWhitelist(uuid.c_str());
                if (current.http_code != 200) {
                    res.status = current.http_code;
                    res.set_content("[]", "application/json");
                    return;
                }
                const auto policy = nlohmann::json::parse(current.json_payload);
                for (const auto& entry : policy.at("list")) {
                    const auto& address = entry.at("address");
                    pending.erase(std::remove(pending.begin(), pending.end(), address), pending.end());
                }
            }
            res.set_content(pending.dump(), "application/json");
        });

    // GET /api/admin/whitelist/active
    // Whitelist mostrata in UI: provvisoria se ci sono modifiche non firmate,
    // altrimenti attiva. Include vincoli temporali per ogni entry.
    // Risposta: array di { address, valid_from, valid_to, schedule }
    SecureApi(svr, "/api/admin/whitelist/active", "GET", CORE_ROLE_ADMIN,
        [](const httplib::Request& req, httplib::Response& res) {
            CoreReplyScope clearReply;
            res.set_header("Cache-Control","no-store");
            CoreResult r = Core_Admin_GetWhitelist(PrivateSession(req).c_str());
            auto j = nlohmann::json::parse(r.json_payload);
            res.status = r.http_code;
            res.set_content(j.value("list", nlohmann::json::array()).dump(), "application/json");
        });

    // POST /api/admin/whitelist/add
    // Aggiunge un indirizzo alla PROVVISORIA (da pending o diretto).
    // NB: la modifica NON e' attiva finche' l'admin non firma via /save.
    // Body JSON: {
    //   "address":    "ef...",          (required)
    //   "valid_from": 1700000000,       (optional, Unix timestamp, 0 = no limit)
    //   "valid_to":   1800000000,       (optional, Unix timestamp, 0 = no limit)
    //   "schedule": [                   (optional, empty = always)
    //     { "days":[1,3,5], "from":"08:00", "to":"18:00" }
    //   ]
    // }
    SecureApi(svr, "/api/admin/whitelist/add", "POST", CORE_ROLE_ADMIN,
        [](const httplib::Request& req, httplib::Response& res) {
            try {
                auto j             = nlohmann::json::parse(req.body);
                std::string addr   = j.value("address",    "");
                std::string name   = j.value("name",       "");
                const bool explicitPolicy = j.contains("valid_from") ||
                    j.contains("valid_to") || j.contains("schedule");
                auto validTime = [&](const char* key) {
                    if (!j.contains(key)) return true;
                    const auto& v = j.at(key);
                    return v.is_number_integer() && v.get<int64_t>() >= 0;
                };
                if (!validTime("valid_from") || !validTime("valid_to") ||
                    (j.contains("schedule") && !j.at("schedule").is_array())) {
                    res.status = 400;
                    res.set_content(R"({"status":"invalid_constraints"})", "application/json");
                    return;
                }
                const auto valid_from = j.value("valid_from", int64_t{0});
                const auto valid_to = j.value("valid_to", int64_t{0});
                const auto sched = j.contains("schedule") ? j.at("schedule").dump() : "";

                CoreReplyScope clearReply;
                res.set_header("Cache-Control","no-store");
                PrivateSession uuid(req);
                CoreResult r{};
                // Never stage an unrestricted approval before a constrained write.
                if (!explicitPolicy) {
                    const auto current = Core_Admin_GetWhitelist(uuid.c_str());
                    if (current.http_code != 200) {
                        res.status = current.http_code;
                        res.set_content(current.json_payload, "application/json");
                        return;
                    }
                    const auto policy = nlohmann::json::parse(current.json_payload);
                    for (const auto& entry : policy.at("list")) {
                        if (entry.at("address") == addr) {
                            res.status = 409;
                            res.set_content(R"({"status":"already_listed"})", "application/json");
                            return;
                        }
                    }
                    r = Core_Admin_ApproveAddress(uuid.c_str(), addr.c_str(),
                                                  name.empty() ? nullptr : name.c_str());
                }
                if (explicitPolicy || r.http_code == 404) {
                    r = Core_Admin_AddAddress(uuid.c_str(), addr.c_str(),
                                              name.empty() ? nullptr : name.c_str(),
                                              valid_from, valid_to,
                                              sched.empty() ? nullptr : sched.c_str());
                }
                uuid.clear();
                res.status = r.http_code;
                res.set_content(r.json_payload, "application/json");
            } catch (...) { res.status = 400; }
        });

    // POST /api/admin/whitelist/remove
    // Rimuove un indirizzo dalla PROVVISORIA e invalida le sue sessioni attive.
    // NB: la modifica NON e' attiva finche' l'admin non firma via /save.
    // Body JSON: { "address": "ef..." }
    SecureApi(svr, "/api/admin/whitelist/remove", "POST", CORE_ROLE_ADMIN,
        [](const httplib::Request& req, httplib::Response& res) {
            try {
                auto j = nlohmann::json::parse(req.body);
                std::string addr = j.value("address", "");
                CoreReplyScope clearReply;
                res.set_header("Cache-Control","no-store");
                CoreResult r = Core_Admin_RemoveAddress(PrivateSession(req).c_str(), addr.c_str());
                res.status = r.http_code;
                res.set_content(r.json_payload, "application/json");
            } catch (...) { res.status = 400; }
        });

    // POST /api/admin/whitelist/save
    // Avvia una sessione ocu:10 per far firmare la whitelist provvisoria
    // all'admin (wallet sr25519). Il frontend mostra il QR del SID ritornato,
    // l'admin firma, il poll su /api/hw/status completa il commit.
    // Risposta: { sid, nonce, status }
    SecureApi(svr, "/api/admin/whitelist/save", "POST", CORE_ROLE_ADMIN,
        [](const httplib::Request& req, httplib::Response& res) {
            CoreReplyScope clearReply;
            res.set_header("Cache-Control","no-store");
            const ocu_web::WebSessionManager::Digest binding(ocu_web::cookie(req));
            CoreResult r = Core_Admin_SaveWhitelist(PrivateSession(req).c_str(), "whitelist");
            if(r.http_code==200) {
                auto reply=nlohmann::json::parse(r.json_payload);
                auto nonce=reply.value("nonce","");WipeText wipe{nonce};
                if(!nonce.empty()&&!ocu_web::sessions.trackWhitelist(binding,nonce)){
                    ocu_web::unavailable(res);return;
                }
            }
            res.status = r.http_code;
            res.set_content(r.json_payload, "application/json");
        });

    // GET /api/admin/whitelist/dirty
    // Ritorna { dirty: true/false } — la provvisoria differisce dall'attiva?
    // Usato dalla UI per ricordare all'admin di firmare e salvare.
    SecureApi(svr, "/api/admin/whitelist/dirty", "GET", CORE_ROLE_ADMIN,
        [](const httplib::Request& req, httplib::Response& res) {
            CoreReplyScope clearReply;
            res.set_header("Cache-Control","no-store");
            CoreResult r = Core_Admin_IsWhitelistDirty(PrivateSession(req).c_str());
            res.status = r.http_code;
            res.set_content(r.json_payload, "application/json");
        });
    // POST /api/admin/whitelist/discard
    // Reverts provisional whitelist to the active (signed) version.
    // Undoes all staged changes.
    SecureApi(svr, "/api/admin/whitelist/discard", "POST", CORE_ROLE_ADMIN,
        [](const httplib::Request& req, httplib::Response& res) {
            CoreReplyScope clearReply;
            res.set_header("Cache-Control","no-store");
            CoreResult r = Core_Admin_DiscardChanges(PrivateSession(req).c_str());
            res.status = r.http_code;
            res.set_content(r.json_payload, "application/json");
    });
    RegisterHardwareSecurity(svr,secureCookie);

    // GET /api/admin/security/status
    // System status: custom PIN, server online, token ID, failed attempts...
    SecureApi(svr, "/api/admin/security/status", "GET", CORE_ROLE_ADMIN,
        [](const httplib::Request& req, httplib::Response& res) {
            CoreReplyScope clearReply;
            res.set_header("Cache-Control","no-store");
            CoreResult r = Core_Admin_GetSecurityStatus(PrivateSession(req).c_str());
            res.status = r.http_code;
            res.set_content(r.json_payload, "application/json");
        });

    // POST /api/admin/security/update-pin
    // Stages the emergency PIN for the selected backend.
    // Body JSON: { "pin": "1234" }
    SecureApi(svr, "/api/admin/security/update-pin", "POST", CORE_ROLE_ADMIN,
        [](const httplib::Request& req, httplib::Response& res) {
            try {
                auto j = nlohmann::json::parse(req.body);
                auto& pin=j.at("pin").get_ref<std::string&>();
                WipeText cleanPin{pin};
                if(!validPinText(pin)){res.status=400;res.set_content(R"({"status":"invalid_pin_format"})","application/json");return;}
                CoreReplyScope clearReply;
                res.set_header("Cache-Control","no-store");
                CoreResult r = Core_Admin_UpdatePin(PrivateSession(req).c_str(), pin.c_str());
                SecureZero(pin.data(),pin.size());
                res.status = r.http_code;
                res.set_content(r.json_payload, "application/json");
            } catch (...) { res.status = 400; }
        });

    // GET /api/admin/logs?n=<righe>
    // Last N lines of the access log (0 = all).
    SecureApi(svr, "/api/admin/logs", "GET", CORE_ROLE_ADMIN,
        [](const httplib::Request& req, httplib::Response& res) {
            int lines = 100;
            if (req.has_param("n")) {
                try { lines = std::stoi(req.get_param_value("n")); } catch (...) {}
            }
            CoreReplyScope clearReply;
            res.set_header("Cache-Control","no-store");
            CoreResult r = Core_Admin_GetLogs(PrivateSession(req).c_str(), lines);
            res.status = r.http_code;
            res.set_content(r.json_payload, "application/json");
        });

    // POST /api/admin/reboot
    // Reboots the system (responds before rebooting, async 500ms).
    SecureApi(svr, "/api/admin/reboot", "POST", CORE_ROLE_ADMIN,
        [](const httplib::Request& req, httplib::Response& res) {
            CoreReplyScope clearReply;
            res.set_header("Cache-Control","no-store");
            CoreResult r = Core_Admin_Reboot(PrivateSession(req).c_str());
            res.status = r.http_code;
            res.set_content(r.json_payload, "application/json");
        });

    // POST /api/admin/route/mode
    // Changes a route's access level at runtime (RAM only, no persistence).
    // Route must have allow_open=true in Core_RegisterRoute.
    // Body: { "pid": "relay", "mode": 0|1|2, "valid_until": 1700000000 }
    //   mode 0 = NORMAL  → restore to GUEST (whitelist)
    //   mode 1 = OPEN    → GUEST becomes NONE (anyone enters, wallet logged)
    //   mode 2 = LOCKED  → GUEST becomes ADMIN (NFT owner only — emergency lockdown)
    //   valid_until: Unix timestamp for automatic revert to NORMAL (0 = manual only)
    SecureApi(svr, "/api/admin/route/mode", "POST", CORE_ROLE_ADMIN,
        [](const httplib::Request& req, httplib::Response& res) {
            try {
                auto j          = nlohmann::json::parse(req.body);
                std::string pid = j.value("pid",         "");
                int         m   = j.value("mode",        0);
                int64_t     vu  = j.value("valid_until", (int64_t)0);
                CoreRouteMode mode = (m == 1) ? CORE_ROUTE_OPEN :
                                     (m == 2) ? CORE_ROUTE_LOCKED : CORE_ROUTE_NORMAL;
                CoreReplyScope clearReply;
                res.set_header("Cache-Control","no-store");
                CoreResult r = Core_SetRouteMode(PrivateSession(req).c_str(), pid.c_str(), mode, vu);
                res.status = r.http_code;
                res.set_content(r.json_payload, "application/json");
            } catch (...) { res.status = 400; }
        });

    // GET /api/admin/routes — registered routes with allow_open flag and current state
    SecureApi(svr, "/api/admin/routes", "GET", CORE_ROLE_ADMIN,
        [](const httplib::Request&, httplib::Response& res) {
            CoreReplyScope clearReply;
            res.set_header("Cache-Control","no-store");
            CoreResult r = Core_GetRoutes();
            res.status = r.http_code;
            res.set_content(r.json_payload, "application/json");
        });

    // GET /api/admin/device/label — device label (open, no auth required)
    svr.Get("/api/admin/device/label", [](const httplib::Request&, httplib::Response& res) {
        CoreReplyScope clearReply;
        res.set_header("Cache-Control","no-store");
        CoreResult r = Core_Admin_GetDeviceLabel();
        res.status = r.http_code;
        res.set_content(r.json_payload, "application/json");
    });

    // POST /api/admin/device/label — imposta label (richiede admin)
    // Body: { "label": "BUILDING-A ENTRANCE" }
    SecureApi(svr, "/api/admin/device/label", "POST", CORE_ROLE_ADMIN,
        [](const httplib::Request& req, httplib::Response& res) {
            try {
                auto j = nlohmann::json::parse(req.body);
                std::string label = j.value("label", "");
                CoreReplyScope clearReply;
                res.set_header("Cache-Control","no-store");
                CoreResult r = Core_Admin_SetDeviceLabel(PrivateSession(req).c_str(), label.c_str());
                res.status = r.http_code;
                res.set_content(r.json_payload, "application/json");
            } catch (...) { res.status = 400; }
        });

    // GET /api/admin/nft/info
    // Open endpoint — no admin session required.
    // Useful during initial provisioning before the NFT is minted.
    svr.Get("/api/admin/nft/info", [](const httplib::Request&, httplib::Response& res) {
        CoreReplyScope clearReply;
        res.set_header("Cache-Control","no-store");
        CoreResult r = Core_Admin_GetNftInfo();
        res.status = r.http_code;
        res.set_content(r.json_payload, "application/json");
    });
    svr.Get("/api/status", [](const httplib::Request&,httplib::Response& res) {
        CoreReplyScope clearReply;
        res.set_header("Cache-Control","no-store");
        CoreResult r=Core_GetPublicStatus();
        res.status=r.http_code;
        res.set_content(r.json_payload,"application/json");
    });
    // GET /api/ownership
    // Public endpoint — no authentication required.
    // Returns whether the admin that signed the whitelist still owns the NFT.
    // Used by the login page to show an ownership warning banner.
    svr.Get("/api/ownership", [](const httplib::Request&, httplib::Response& res) {
        CoreReplyScope clearReply;
        res.set_header("Cache-Control","no-store");
        CoreResult r = Core_GetOwnershipStatus();
        res.status = r.http_code;
        res.set_content(r.json_payload, "application/json");
    });
    // =========================================================================
    // 4. LOGOUT
    // =========================================================================
    svr.Post("/api/logout", [secureCookie](const httplib::Request& req, httplib::Response& res) {
        ocu_web::logout(req,res,secureCookie);
    });

    // =========================================================================
    // 5. PAGINE HTML — iniettate da main.cpp via extraRoutes
    //
    // Registered last: must not overlap with the SDK API routes above.
    // The integrator chooses the template and content for each page.
    // =========================================================================
    for (const auto& route : extraRoutes) {
        SecureApi(svr, route.path, route.method, route.minRole, route.handler);
    }
}

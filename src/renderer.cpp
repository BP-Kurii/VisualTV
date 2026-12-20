// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "renderer.hpp"
#include "i18n.hpp"
#include "net.hpp"
#include "util.hpp"

namespace visualtv {

Renderer::Result Renderer::action(Service svc, const std::string& name,
                                  const std::vector<std::pair<std::string, std::string>>& args) {
    std::string type, url;
    switch (svc) {
        case Service::AVTransport: type = "urn:schemas-upnp-org:service:AVTransport:1"; url = dev_.av_control; break;
        case Service::RenderingControl: type = "urn:schemas-upnp-org:service:RenderingControl:1"; url = dev_.rc_control; break;
        case Service::ConnectionManager: type = "urn:schemas-upnp-org:service:ConnectionManager:1"; url = dev_.cm_control; break;
    }
    Result r;
    if (url.empty()) { r.error = i18n::tr("core.renderer.no_service"); return r; }

    std::string body =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
        "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
        "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>"
        "<u:" + name + " xmlns:u=\"" + type + "\">";
    for (auto& [k, v] : args) body += "<" + k + ">" + xml_escape(v) + "</" + k + ">";
    body += "</u:" + name + "></s:Body></s:Envelope>";

    auto resp = http_request("POST", url,
                             {{"Content-Type", "text/xml; charset=\"utf-8\""},
                              {"SOAPACTION", "\"" + type + "#" + name + "\""}},
                             body, (name == "SetAVTransportURI" || name == "Play") ? 20000 : 6000);
    // (the LG opens the stream while handling SetAVTransportURI/Play and answers only when data arrives –
    //  live sources like the screen capture need a few seconds for their first bytes)
    if (!resp) { r.error = i18n::tr("core.renderer.no_answer"); return r; }
    r.body = resp->body;
    if (resp->status != 200) {
        std::string code = trim(xml_tag(resp->body, "errorCode").value_or("?"));
        std::string desc = trim(xml_tag(resp->body, "errorDescription").value_or(""));
        r.error = i18n::fmt("core.renderer.upnp_error", {code + (desc.empty() ? "" : " (" + desc + ")"), name});
        return r;
    }
    r.ok = true;
    return r;
}

Renderer::Result Renderer::set_uri(const std::string& uri, const std::string& didl) {
    return action(Service::AVTransport, "SetAVTransportURI",
                  {{"InstanceID", "0"}, {"CurrentURI", uri}, {"CurrentURIMetaData", didl}});
}

Renderer::Result Renderer::play() {
    return action(Service::AVTransport, "Play", {{"InstanceID", "0"}, {"Speed", "1"}});
}

Renderer::Result Renderer::pause() { return action(Service::AVTransport, "Pause", {{"InstanceID", "0"}}); }
Renderer::Result Renderer::stop() { return action(Service::AVTransport, "Stop", {{"InstanceID", "0"}}); }

Renderer::Result Renderer::seek(double seconds) {
    if (seconds < 0) seconds = 0;
    return action(Service::AVTransport, "Seek", {{"InstanceID", "0"}, {"Unit", "REL_TIME"}, {"Target", fmt_time(seconds)}});
}

std::optional<Renderer::Position> Renderer::position() {
    auto r = action(Service::AVTransport, "GetPositionInfo", {{"InstanceID", "0"}});
    if (!r.ok) return std::nullopt;
    Position p;
    p.rel = parse_time(xml_tag(r.body, "RelTime").value_or(""));
    p.duration = parse_time(xml_tag(r.body, "TrackDuration").value_or(""));
    p.uri = trim(xml_unescape(xml_tag(r.body, "TrackURI").value_or("")));
    return p;
}

std::string Renderer::transport_state() {
    auto r = action(Service::AVTransport, "GetTransportInfo", {{"InstanceID", "0"}});
    if (!r.ok) return "";
    return trim(xml_tag(r.body, "CurrentTransportState").value_or(""));
}

std::optional<int> Renderer::volume() {
    auto r = action(Service::RenderingControl, "GetVolume", {{"InstanceID", "0"}, {"Channel", "Master"}});
    if (!r.ok) return std::nullopt;
    auto v = xml_tag(r.body, "CurrentVolume");
    if (!v) return std::nullopt;
    return std::atoi(v->c_str());
}

Renderer::Result Renderer::set_volume(int v) {
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    return action(Service::RenderingControl, "SetVolume",
                  {{"InstanceID", "0"}, {"Channel", "Master"}, {"DesiredVolume", std::to_string(v)}});
}

std::optional<bool> Renderer::mute() {
    auto r = action(Service::RenderingControl, "GetMute", {{"InstanceID", "0"}, {"Channel", "Master"}});
    if (!r.ok) return std::nullopt;
    auto v = trim(xml_tag(r.body, "CurrentMute").value_or("0"));
    return v == "1" || lower(v) == "true";
}

Renderer::Result Renderer::set_mute(bool m) {
    return action(Service::RenderingControl, "SetMute",
                  {{"InstanceID", "0"}, {"Channel", "Master"}, {"DesiredMute", m ? "1" : "0"}});
}

}  // namespace visualtv

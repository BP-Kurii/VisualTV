// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// HDMI-CEC – shipped plugin: switches a TV that is connected to this PC by HDMI on and off with
// cec-client (libcec; Linux: sudo apt install cec-utils). Needs a CEC-capable HDMI adapter (e.g. a
// Pulse-Eight USB adapter or a Raspberry Pi) – most PC graphics cards can't send CEC.
#include "visualtv_sdk.hpp"

#include <cstdlib>
#include <string>

using namespace lgsdk;

namespace {

const char* kPlugin = "de.visualtv.cec";

bool have_cec_client() {
#ifdef _WIN32
    return std::system("where cec-client >NUL 2>NUL") == 0;
#else
    return std::system("command -v cec-client >/dev/null 2>&1") == 0;
#endif
}

int run(const char* cmd) {
    const int addr = int(param(kPlugin, "power", "addr"));
    std::string c = std::string("echo ") + cmd + " " + std::to_string(addr) + " | cec-client -s -d 1";
#ifdef _WIN32
    c += " >NUL 2>NUL";
#else
    c += " >/dev/null 2>&1";
#endif
    return std::system(c.c_str()) == 0 ? 1 : 0;
}

int matches(const VtDeviceInfo*) {
    static const bool ok = have_cec_client();
    return ok ? 1 : 0;
}
int off(const VtDeviceInfo*) { return run("standby"); }
int on(const VtDeviceInfo*) { return run("on"); }

const VtParam kParams[] = {
    choice("addr", "CEC-Gerät", "Fernseher (0)|Aufnahmegerät 1 (1)|Aufnahmegerät 2 (2)|Tuner 1 (3)|Abspielgerät 1 (4)", 0, 0,
           "Welches Gerät am HDMI-Bus geschaltet wird – normalerweise der Fernseher"),
};
const VtTvControl kPower = {header(sizeof(VtTvControl), "power", "Ein/Aus über HDMI-CEC",
                                   "Schaltet einen per HDMI angeschlossenen Fernseher mit cec-client ein und aus"),
                            &matches, &off, &on};

const VtExtension kExt[] = {extension(VT_EXT_TV_CONTROL, &kPower, kParams, false)};

}  // namespace

VTSDK_PLUGIN(plugin_info(kPlugin, "HDMI-CEC", kExt)
                 .version("1.0")
                 .author("Patrick Baumgartner")
                 .released("2026-11-07")
                 .website("https://github.com/Pulse-Eight/libcec")
                 .about("Ein-/Ausschalten über HDMI-CEC für einen Fernseher, der per HDMI am PC hängt. Braucht cec-client "
                        "(Linux: sudo apt install cec-utils) und einen CEC-fähigen HDMI-Adapter.")
                 .license_("Apache-2.0"))

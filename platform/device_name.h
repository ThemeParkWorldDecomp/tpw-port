// device_name.h: a screen's, a sound device's or a gamepad's name for the log, without what a person put in it. Most names are
// a model's ("DELL U2720Q", "Speakers (Realtek(R) Audio)"), which a report needs; but a phone, a tablet, a television or a pair
// of headphones carries the name its owner gave it, and that is often the owner's own ("Sam's iPad"). No system says which of
// the two a name is, so each word is looked at: the makers' and the devices' words below stay, and so does a model's number
// (at least two digits, and no more than three letters in a row); every other word becomes a *: "* iPad".
#pragma once
#include <cstring>
#include <string>

namespace tpw {

inline std::string DeviceNameForLog(const char* name) {
    static const char* const kWords[] = {
        // what it is
        "a", "airplay", "airpods", "analog", "analogue", "audio", "aux", "bluetooth", "box", "built", "builtin", "chat", "color",
        "controller", "curved", "definition", "default", "desktop", "device", "digital", "display", "displayport", "dock", "dongle", "dp", "dual",
        "dummy", "earphones", "ext", "external", "for", "front", "game", "gamepad", "gaming", "generic", "hands-free", "hd", "hdmi",
        "hdr", "headphone", "headphones", "headset", "high", "in", "input", "integrated", "internal", "ipad", "iphone", "jack", "joystick",
        "laptop", "lcd", "led", "line", "mac", "macbook", "mini", "mirror", "monitor", "no", "of", "oled", "on", "optical", "out", "output",
        "panel", "pc", "phone", "plug", "pnp", "portable", "pro", "projector", "qled", "rear", "receiver", "remote", "retina", "s/pdif",
        "screen", "sidecar", "sound", "soundbar", "spdif", "speaker", "speakers", "stereo", "studio", "surround", "system", "the",
        "touch", "tv", "ultra", "ultrawide", "uhd", "unknown", "usb", "usb-c", "virtual", "wide", "wired", "wireless", "with", "xdr", "4k", "5k", "8k",
        // who made it, and what they call it
        "acer", "aoc", "aorus", "alienware", "amd", "analogix", "android", "aoa", "apple", "arctis", "asus", "asustek", "ati", "audioengine",
        "beats", "benq", "beyond", "boe", "bose", "bravia", "cirrus", "cmedia", "c-media", "conexant", "corsair", "creative", "cuo", "auo", "dell",
        "dualsense", "dualshock", "edge", "edifier", "elite", "eizo", "epson", "focusrite", "fosi", "gigabyte", "google", "gn", "hewlett", "hisense",
        "hitachi", "hp", "hyperx", "iiyama", "innolux", "intel", "ivo", "jabra", "jbl", "joy-con", "joy-cons", "koorui", "lenovo", "lg",
        "logic", "logitech", "marshall", "microsoft", "monoprice", "msi", "nec", "nintendo", "nvidia", "odyssey", "oculus", "packard",
        "panasonic", "parallels", "philips", "pixio", "playstation", "plantronics", "poly", "predator", "ps", "ps2", "ps3", "ps4", "ps5",
        "qemu", "quest", "razer", "realtek", "roku", "rog", "samsung", "sansui", "sceptre", "scarlett", "sennheiser", "series", "sharp", "sonos",
        "sony", "soundcore", "steam", "deck", "steelseries", "strix", "switch", "tcl", "thinkvision", "toshiba", "turtle", "beach", "tuf",
        "valve", "viewsonic", "vizio", "vmware", "virtualbox", "vesa", "westinghouse", "xbox", "one", "360", "xiaomi", "yamaha", "zowie", "8bitdo",
        "computer", "corp", "corporation", "inc", "co", "ltd", "electronics", "electric", "r", "tm", "s", "x"};
    if (name == nullptr) return "?";
    const std::string text = name;
    const auto inWord = [](unsigned char c) { return c > ' ' && c != '(' && c != ')' && c != '"' && c != ',' && c != ':' && c != '[' && c != ']' && c != ';'; };
    std::string shown;
    for (size_t at = 0; at < text.size();) {
        if (!inWord(static_cast<unsigned char>(text[at]))) {
            shown += text[at++];
            continue;
        }
        size_t end = at;
        while (end < text.size() && inWord(static_cast<unsigned char>(text[end]))) ++end;
        const std::string word = text.substr(at, end - at);
        at = end;
        std::string low = word;
        int digits = 0, capitals = 0, others = 0, row = 0, longest = 0;   // row: letters one after another
        for (char& c : low) {
            if (c >= '0' && c <= '9') ++digits;
            else if (c >= 'A' && c <= 'Z') { ++capitals; c = static_cast<char>(c + 32); }
            else if (c != '-' && c != '/' && c != '.' && c != '_') ++others;
            row = c >= 'a' && c <= 'z' ? row + 1 : 0;
            if (row > longest) longest = row;
        }
        bool known = digits > 0 && capitals == 0 && others == 0;                    // a size, a count: "27", "7.1"
        known = known || (digits >= 2 && others <= 1 && longest <= 3 && word.size() <= 16);         // a model: "U2720Q", "C49RG9x"
        for (const char* one : kWords) known = known || low == one;
        const size_t dash = low.find('-');
        if (!known && dash != std::string::npos && dash > 0) {                      // "Built-in", "Hi-Fi"
            const std::string first = low.substr(0, dash), second = low.substr(dash + 1);
            bool a = false, b = false;
            for (const char* one : kWords) a = a || first == one, b = b || second == one;
            known = a && b;
        }
        shown += known ? word : std::string("*");
    }
    return shown.empty() ? "?" : shown;
}

}  // namespace tpw

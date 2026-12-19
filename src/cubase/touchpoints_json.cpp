// cubase.json of Currentern: the touchpoint table (touchpoints.cpp) in the MODS.md "Merge-ready internals" form.
//
// Method: the table is C++ data, so the file is written by code that walks that data, never parsed back out of the source
// text. The self-test (tests/currentern_selftest.cpp) and the currentern-cubase-json tool link this unit with
// touchpoints.cpp; the test fails when cubase.json differs from what the table gives. Regenerate with
// `currentern-cubase-json --write <path>`.
//
// Mapping (one table row -> one entry; a map symbol used in several ways is one entry with all its uses):
//   Func / Call -> "symbols" (use: call; kind func / call)       Global -> "symbols" (use: read; kind global)
//   Hook        -> "symbols" (use: hook)
//   Patch       -> "patches" (the symbol, the offset into it, the expected and the replacement bytes) and the patched symbol
//                  in "symbols" (use: patch)
//   Rtti        -> "vtables" (rtti + offset 0, no slot)
//   Vslot with an RTTI class -> "vtables" (rtti + slot, "holds": the map symbol the slot must hold)
//   ClassName   -> "classes" (FObject class name for isTypeOf)
//   Raw         -> "raw" (a raw RVA)
//   Offset / Value / Vslot without an RTTI class -> "offsets" (the number); their metadata and check sit in "probes"
// The table has one text per row for "where it was read and how it is checked": it is the entry's "note" (the "check" of an
// entry in "probes").
#include "touchpoints_json.h"

#include "touchpoints.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <utility>
#include <vector>

namespace currentern::cubase {

namespace {

constexpr const char* kModId = "currentern";

std::string quote(const char* s)
{
    std::string o = "\"";
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s ? s : ""); *p; ++p) {
        switch (*p) {
            case '"':  o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (*p < 0x20) {
                    char b[8];
                    std::snprintf(b, sizeof b, "\\u%04x", *p);
                    o += b;
                } else {
                    o += static_cast<char>(*p);
                }
        }
    }
    return o + "\"";
}

std::string hex(uint64_t v)
{
    char b[24];
    std::snprintf(b, sizeof b, "0x%llX", static_cast<unsigned long long>(v));
    return b;
}

std::string hexBytes(const uint8_t* p, uint32_t n)
{
    std::string o;
    for (uint32_t i = 0; i < n; ++i) {
        char b[4];
        std::snprintf(b, sizeof b, "%02X", p[i]);
        o += (i ? " " : "") + std::string(b);
    }
    return o;
}

// "a, b c" -> ["a", "b", "c"]
std::vector<std::string> words(const char* s)
{
    std::vector<std::string> out;
    std::string cur;
    for (const char* p = s ? s : ""; ; ++p) {
        if (*p == ',' || *p == ' ' || *p == ';' || *p == '\0') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
            if (*p == '\0') break;
        } else {
            cur += *p;
        }
    }
    return out;
}

void addUnique(std::vector<std::string>& v, const std::string& s)
{
    if (s.empty()) return;
    for (const auto& x : v) {
        if (x == s) return;
    }
    v.push_back(s);
}

std::string joined(const std::vector<std::string>& v, const char* sep)
{
    std::string o;
    for (size_t i = 0; i < v.size(); ++i) o += (i ? sep : "") + v[i];
    return o;
}

// One JSON object on one line: { "key": value, ... }
struct Obj {
    std::string body;

    void raw(const char* k, const std::string& rendered)
    {
        if (!body.empty()) body += ", ";
        body += quote(k) + ": " + rendered;
    }
    void str(const char* k, const std::string& v)
    {
        if (!v.empty()) raw(k, quote(v.c_str()));
    }
    void num(const char* k, int64_t v) { raw(k, std::to_string(v)); }
    void list(const char* k, const std::vector<std::string>& v)
    {
        std::string a = "[";
        for (size_t i = 0; i < v.size(); ++i) a += (i ? ", " : "") + quote(v[i].c_str());
        raw(k, a + "]");
    }
    std::string text() const { return "{ " + body + " }"; }
};

// An ordered map name -> rendered value. A name twice in one section is an error: the file would drop one of the rows.
struct Section {
    std::vector<std::pair<std::string, std::string>> items;

    void add(const std::string& name, const std::string& rendered)
    {
        for (const auto& it : items) {
            if (it.first == name) throw std::runtime_error("touchpoint name used twice in one section: " + name);
        }
        items.emplace_back(name, rendered);
    }
    void write(std::string& out, const char* title) const
    {
        if (items.empty()) return;
        out += ",\n  " + quote(title) + ": {\n";
        for (size_t i = 0; i < items.size(); ++i) {
            out += "    " + quote(items[i].first.c_str()) + ": " + items[i].second + (i + 1 < items.size() ? ",\n" : "\n");
        }
        out += "  }";
    }
};

struct Sym {
    std::string name, sig, kind;
    uint32_t    rva = 0;
    int32_t     adjust = 0, dispAt = 0, len = 0;
    uint8_t     rung = 0;
    std::vector<std::string> use, categories, users, builds, notes;
};

const char* s(const char* p) { return p ? p : ""; }

// rung, category, users, builds, note of an entry that carries its own metadata
void meta(Obj& o, const Touchpoint& t)
{
    o.raw("rung", std::to_string(t.rung));
    o.str("category", s(t.category));
    o.str("users", s(t.users));
    o.list("builds", words(t.builds));
    o.str("note", s(t.check));
}

// withText false: the row's users and check text describe a patch, not the symbol (kept in the patch entry)
void addSymbolUse(std::vector<Sym>& syms, const std::string& name, const Touchpoint& t, const char* kind, const char* use,
                  bool withText = true)
{
    Sym* sy = nullptr;
    for (auto& x : syms) {
        if (x.name == name) sy = &x;
    }
    const std::string sig = s(t.sig);
    if (!sy) {
        syms.emplace_back();
        sy = &syms.back();
        sy->name = name;
        sy->rva = t.rva;
        sy->sig = sig;
        sy->kind = kind;
        sy->adjust = t.adj;
        sy->dispAt = t.dispAt;
        sy->len = t.len;
        sy->rung = t.rung;
    } else if (sy->rva != t.rva || sy->sig != sig || sy->kind != kind) {
        throw std::runtime_error("symbol with two different values: " + name);
    }
    addUnique(sy->use, use);
    addUnique(sy->categories, s(t.category));
    if (withText) addUnique(sy->users, s(t.users));
    for (const auto& b : words(t.builds)) addUnique(sy->builds, b);
    if (withText) addUnique(sy->notes, s(t.check));
}

} // namespace

std::string touchpointsJson()
{
    Section patches, vtables, classes, offsets, raws, probes;
    std::vector<Sym> syms;

    for (size_t i = 0; i < kTouchpointCount; ++i) {
        const Touchpoint& t = kTouchpoints[i];
        const std::string name = s(t.id);
        switch (t.kind) {
            case TpKind::Func:   addSymbolUse(syms, name, t, "func", "call"); break;
            case TpKind::Call:   addSymbolUse(syms, name, t, "call", "call"); break;
            case TpKind::Global: addSymbolUse(syms, name, t, "global", "read"); break;
            case TpKind::Hook:   addSymbolUse(syms, name, t, "func", "hook"); break;
            case TpKind::Patch: {
                addSymbolUse(syms, s(t.expect), t, "func", "patch", false);
                Obj o;
                o.str("symbol", s(t.expect));
                o.num("offset", t.value);
                o.str("expect", hexBytes(t.bytes, t.nbytes));
                if (t.patched) o.str("replace", hexBytes(t.patched, t.nbytes));
                else o.raw("replace", "null");          // chosen at run time (the step cap setting)
                meta(o, t);
                patches.add(name, o.text());
                break;
            }
            case TpKind::Rtti: {
                Obj o;
                o.str("rtti", s(t.rtti));
                o.num("offset", 0);
                meta(o, t);
                vtables.add(name, o.text());
                break;
            }
            case TpKind::ClassName: {
                Obj o;
                meta(o, t);
                classes.add(name, o.text());
                break;
            }
            case TpKind::Vslot:
                if (t.rtti) {
                    Obj o;
                    o.str("rtti", s(t.rtti));
                    o.num("offset", 0);
                    o.num("slot", t.value);
                    o.str("holds", s(t.expect));
                    meta(o, t);
                    vtables.add(name, o.text());
                } else {                                  // a slot with no class to look up: a plain number
                    offsets.add(name, std::to_string(t.value));
                    Obj p;
                    p.str("check", s(t.check));
                    p.raw("rung", std::to_string(t.rung));
                    p.str("category", s(t.category));
                    p.str("users", s(t.users));
                    p.list("builds", words(t.builds));
                    probes.add(name, p.text());
                }
                break;
            case TpKind::Offset:
            case TpKind::Value: {
                offsets.add(name, std::to_string(t.value));
                Obj p;
                p.str("check", s(t.check));
                p.raw("rung", std::to_string(t.rung));
                p.str("category", s(t.category));
                p.str("users", s(t.users));
                p.list("builds", words(t.builds));
                probes.add(name, p.text());
                break;
            }
            case TpKind::Raw: {
                Obj o;
                o.str("rva", hex(t.rva));
                meta(o, t);
                raws.add(name, o.text());
                break;
            }
        }
    }

    Section symbols;
    for (const auto& sy : syms) {
        Obj o;
        o.str("rva", hex(sy.rva));
        o.str("sig", sy.sig);
        o.str("kind", sy.kind);
        if (sy.adjust) o.num("adjust", sy.adjust);
        if (sy.kind == "global") {
            o.num("dispAt", sy.dispAt);
            o.num("len", sy.len);
        }
        o.list("use", sy.use);
        o.list("categories", sy.categories);
        o.raw("rung", std::to_string(sy.rung));
        o.str("users", joined(sy.users, "; "));
        o.list("builds", sy.builds);
        o.str("note", joined(sy.notes, "; "));
        symbols.add(sy.name, o.text());
    }

    // the builds and the reason every row shares go to the top of the file
    bool sameBuilds = true, sameReason = true;
    for (size_t i = 1; i < kTouchpointCount; ++i) {
        sameBuilds = sameBuilds && std::strcmp(kTouchpoints[i].builds, kTouchpoints[0].builds) == 0;
        sameReason = sameReason && std::strcmp(kTouchpoints[i].reason, kTouchpoints[0].reason) == 0;
    }
    if (!sameReason) throw std::runtime_error("rows with different reasons: the file has one reason for the whole table");

    std::string out = "{\n  \"mod\": " + quote(kModId);
    if (sameBuilds && kTouchpointCount) out += ",\n  \"build\": " + quote(kTouchpoints[0].builds);
    if (kTouchpointCount) out += ",\n  \"reason\": " + quote(kTouchpoints[0].reason);
    symbols.write(out, "symbols");
    patches.write(out, "patches");
    vtables.write(out, "vtables");
    classes.write(out, "classes");
    offsets.write(out, "offsets");
    raws.write(out, "raw");
    probes.write(out, "probes");
    out += "\n}\n";
    return out;
}

namespace {

std::string lineAt(const std::string& text, size_t n)
{
    size_t pos = 0;
    for (size_t i = 0; i < n && pos != std::string::npos; ++i) {
        pos = text.find('\n', pos);
        if (pos != std::string::npos) ++pos;
    }
    if (pos == std::string::npos) return "(end of file)";
    const size_t end = text.find('\n', pos);
    std::string l = text.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
    if (l.size() > 160) l = l.substr(0, 160) + "...";
    return l;
}

} // namespace

std::string compareCubaseJson(const char* path)
{
    std::string want;
    try {
        want = touchpointsJson();
    } catch (const std::exception& e) {
        return std::string("the table cannot be written as cubase.json: ") + e.what();
    }
    std::ifstream f(path, std::ios::binary);
    if (!f) return std::string("cannot read ") + path;
    std::string have((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    have.erase(std::remove(have.begin(), have.end(), '\r'), have.end());
    if (have == want) return std::string();
    size_t line = 0;
    for (size_t i = 0, a = 0; i <= std::min(have.size(), want.size()); ++i) {
        if (i == std::min(have.size(), want.size()) || have[i] != want[i]) {
            line = a;
            break;
        }
        if (have[i] == '\n') ++a;
    }
    return "cubase.json differs from the touchpoint table at line " + std::to_string(line + 1) + "\n  file : " + lineAt(have, line)
           + "\n  table: " + lineAt(want, line) + "\nregenerate it with currentern-cubase-json --write <path to cubase.json>";
}

bool writeCubaseJson(const char* path)
{
    std::string text;
    try {
        text = touchpointsJson();
    } catch (const std::exception&) {
        return false;
    }
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(f);
}

} // namespace currentern::cubase

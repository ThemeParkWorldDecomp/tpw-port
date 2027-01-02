// An older disc plus EA's 2.0 update, dropped in every order (assets/update20.h), on a made-up disc and a made-up update
// this test writes itself. The only real 2.0 files are four small settings files the launcher already has built in
// (sam_originals.h): their "old versions" here are invented, and so are all the disc's other files. So the four can
// come out right, and every other result of the made-up update is one the importer must refuse.
#include "importer.h"
#include "sam_defaults.h"
#include "sam_originals.h"
#include "sha256.h"
#include "update20.h"
#include "rtp_writer.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <set>

using namespace tpw::assets;
namespace fs = std::filesystem;
using rtpwriter::Bytes;
using rtpwriter::PatchFile;

static int failures = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { std::cerr << __LINE__ << ": " #x "\n"; ++failures; } } while (0)

namespace {

void Write(const std::string& path, const Bytes& bytes) {
    fs::create_directories(fs::path(path).parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
Bytes Read(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(in), {});
}
bool Has(const std::vector<std::string>& list, const std::string& s) { return std::count(list.begin(), list.end(), s) != 0; }
bool Mentions(const std::vector<std::string>& list, const std::string& part) {
    for (const std::string& s : list)
        if (s.find(part) != std::string::npos) return true;
    return false;
}

const char* const kWhole = "data/_Resolution.sam";
const char* const kChanged[] = {"data/high.sam", "data/med.sam", "data/levels/fantasy/Standard.sam"};
const char* const kWad = "data/levels/space/rides/moonshot.wad";    // a result of the right size with other content
const char* const kWad2 = "data/levels/space/rides/shocker.wad";    // and one of a size no file of the game has
const char* const kOtherWads[] = {
    "data/levels/fantasy/hoarding.wad",       "data/levels/fantasy/rides/b_drip.wad", "data/levels/fantasy/rides/jelly.wad",
    "data/levels/hallow/hoarding.wad",        "data/levels/hallow/rides/c_hade.wad",  "data/levels/hallow/rides/coasta.wad",
    "data/levels/hallow/rides/haunt.wad",     "data/levels/hallow/rides/phantom.wad", "data/levels/jungle/rides/coaster1.wad",
    "data/levels/jungle/rides/minecart.wad",  "data/levels/space/rides/bouncy.wad",
};

Bytes New(const char* dest) {
    const SamDefault* d = FindSamDefault("us-pc", dest);
    return d ? Bytes(d->text, d->text + d->size) : Bytes{};
}
// The invented older version: a line of its own in the middle, and a few bytes that are not the same.
Bytes Old(const char* dest) {
    Bytes b = New(dest);
    const Bytes line = rtpwriter::ToBytes("# an older line this test made up\r\n");
    b.insert(b.begin() + static_cast<std::ptrdiff_t>(b.size() / 2), line.begin(), line.end());
    b[b.size() / 3] = '#';
    return b;
}
Bytes OldWad(const char* dest) { return rtpwriter::ToBytes(std::string("an invented old wad: ") + dest); }
Bytes NewWad(const char* dest) {
    Bytes b = rtpwriter::ToBytes(std::string("an invented new wad: ") + dest);
    const ManifestRecord* r = FindByDest(kEditionUsPc, dest);
    if (r && std::string(dest) == kWad) b.resize(static_cast<size_t>(ManifestHashes()[r->first_hash].size), 7);
    return b;
}

PatchFile TheUpdate() {
    PatchFile file;
    file.Whole(kWhole, New(kWhole));
    for (const char* dest : {kWad, kWad2})
        file.Modify(dest, OldWad(dest), NewWad(dest), rtpwriter::Edits(OldWad(dest), NewWad(dest)));
    for (const char* dest : kChanged) file.Modify(dest, Old(dest), New(dest), rtpwriter::Edits(Old(dest), New(dest)));
    file.Whole("data/Language/Dutch/UITEXT.str", rtpwriter::ToBytes("no text table of the game"));
    file.Whole("notes.txt", rtpwriter::ToBytes("a file the game does not have"));
    return file;
}

struct Place {
    std::string root, disc, update, data;
    unsigned editions = kEditionUsPc | kEditionEurPc | kEditionLanguages;
    std::set<std::string> seenBySupplement;

    explicit Place(const std::string& where) : root(where), disc(where + "/disc"), update(where + "/update"), data(where + "/data") {
        Write(disc + "/data/low.sam", New("data/low.sam"));  // the same in both versions: this makes the edition be there
        for (const char* dest : kChanged) Write(disc + "/" + dest, Old(dest));
        for (const char* dest : kOtherWads) Write(disc + "/" + dest, OldWad(dest));
        for (const char* dest : {kWad, kWad2}) Write(disc + "/" + dest, OldWad(dest));
        Write(update + "/PATCH.RTP", TheUpdate().End());
    }
    ImporterConfig Config() {
        ImporterConfig cfg;
        cfg.dataRoot = data;
        cfg.editions = editions;
        cfg.sourceSupplement = [this](Source& source, const std::atomic<bool>&) {
            for (const Entry& e : source.Entries()) seenBySupplement.insert(e.path);
            return SupplementResult{};
        };
        return cfg;
    }
    ImportReport Drop(const std::vector<std::string>& paths) {
        Importer imp(Config());
        std::string err;
        CHECK(imp.Open(err));
        const ImportReport report = imp.Import(paths);
        Sound();
        return report;
    }
    std::string Path(Edition ed, const char* dest) {
        return Importer(Config()).DestinationPath(ed, *FindByDest(ed, dest));
    }
    bool Is(const char* dest, const Bytes& bytes) {
        for (Edition ed : {kEditionUsPc, kEditionEurPc})
            if (Read(Path(ed, dest)) != bytes) return false;
        return true;
    }
    bool Absent(const char* dest) {
        for (Edition ed : {kEditionUsPc, kEditionEurPc})
            if (fs::exists(Path(ed, dest))) return false;
        return true;
    }
    size_t Made() {
        size_t n = Is(kWhole, New(kWhole));
        for (const char* dest : kChanged) n += Is(dest, New(dest));
        return n;
    }
    // After every drop: whatever is in a game folder is a file the manifest accepts there, and nothing is left half
    // done. `edits`: files the test itself put there.
    std::set<std::string> edits;
    void Sound() {
        const ImporterConfig cfg = Config();
        Importer imp(cfg);
        std::map<std::string, const ManifestRecord*> may;
        std::set<std::string> folders;
        for (size_t i = 0; i < ManifestRecordCount(); ++i)
            for (Edition ed : {kEditionUsPc, kEditionEurPc, kEditionLanguages})
                if (ManifestRecords()[i].editions & ed)
                    may[fs::path(imp.DestinationPath(ed, ManifestRecords()[i])).generic_string()] = &ManifestRecords()[i];
        for (Edition ed : {kEditionUsPc, kEditionEurPc, kEditionLanguages}) folders.insert(imp.GameFolder(ed));
        for (const std::string& folder : folders) {
            if (!fs::exists(folder)) continue;
            for (const auto& e : fs::recursive_directory_iterator(folder)) {
                if (!e.is_regular_file()) continue;
                const std::string path = e.path().generic_string();
                if (edits.count(path)) continue;
                const Bytes bytes = Read(path);
                const auto it = may.find(path);
                bool right = false;
                if (it != may.end())
                    for (const ManifestRecord* r : FindByContent(bytes.size(), Sha256::Of(bytes.data(), bytes.size()).bytes))
                        right = right || r == it->second;
                if (!right) std::cerr << "not a file of the game: " << path << "\n";
                CHECK(right);
            }
        }
        const std::string staging = data + "/assets/.staging";
        CHECK(!fs::exists(staging) || fs::is_empty(staging));
    }
};

bool Refused(const ImportReport& report) {
    return report.update20.refused == std::vector<std::string>{kWad, kWad2};
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string root = argv[1] + std::string("/update20-") +
                             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    if (fs::exists(root)) return 2;
    tpw::launcher::RegisterSamOriginals();
    for (const char* dest : {kWhole, kChanged[0], kChanged[1], kChanged[2], "data/low.sam"}) {
        const Bytes b = New(dest);
        CHECK(!b.empty() && !FindByContent(b.size(), Sha256::Of(b.data(), b.size()).bytes).empty());
    }
    if (failures) return 1;
    int n = 0;
    auto place = [&] { return Place(root + "/" + std::to_string(++n)); };

    {   // both at once, in either order
        for (bool updateFirst : {false, true}) {
            Place p = place();
            const ImportReport r = updateFirst ? p.Drop({p.update, p.disc}) : p.Drop({p.disc, p.update});
            CHECK(r.errors.empty() && p.Made() == 4);
            CHECK(r.update20.older && r.update20.seen && r.update20.known && r.update20.written == 8);
            CHECK(Refused(r) && p.Absent(kWad) && p.Absent(kWad2));
            // what the update brought is no longer "another version"; what it could not bring is
            for (const char* dest : kChanged) CHECK(!Has(r.differentVersions, dest));
            CHECK(Has(r.differentVersions, kWad));
            CHECK(!Has(r.differentVersions, kWhole));
            CHECK(r.Summary().find("8 of them made with EA's 2.0 update.") != std::string::npos);
            // the update's own files are never handed on as a dropped translation would be
            CHECK(!p.seenBySupplement.empty());
            for (const std::string& path : p.seenBySupplement) CHECK(path.find("UITEXT") == std::string::npos);
            CHECK(r.translations.empty() && r.notTranslations.empty());
        }
    }
    {   // the disc first
        Place p = place();
        ImportReport r = p.Drop({p.disc});
        CHECK(r.errors.empty() && r.update20.older && !r.update20.seen && !r.update20.known && p.Made() == 0);
        for (const char* dest : kChanged) CHECK(Has(r.differentVersions, dest) && p.Absent(dest));
        CHECK(r.Summary().find("The disc is from before EA's 2.0 update.") != std::string::npos);
        // the old files are kept outside the game folders, and so is the update
        CHECK(fs::exists(p.data + "/assets/update20/old"));
        r = p.Drop({p.update});
        CHECK(r.errors.empty() && !r.update20.older && r.update20.seen && r.update20.written == 8 && p.Made() == 4);
        CHECK(Refused(r));
        // again: nothing new, nothing lost
        r = p.Drop({p.update});
        CHECK(r.errors.empty() && r.written == 0 && r.update20.written == 0 && p.Made() == 4 && Refused(r));
        r = p.Drop({p.disc});
        CHECK(r.errors.empty() && r.written == 0 && p.Made() == 4);
        // a file lost later comes back from what is kept, with the disc or the update alone
        fs::remove(p.Path(kEditionUsPc, kChanged[0]));
        r = p.Drop({p.disc});
        CHECK(r.update20.written == 1 && p.Made() == 4);
    }
    {   // the update first
        Place p = place();
        ImportReport r = p.Drop({p.update});
        CHECK(r.errors.empty() && r.written == 0 && r.matched == 0);
        CHECK(r.update20.seen && r.update20.known && r.update20.waiting && !r.update20.older && r.update20.refused.empty());
        CHECK(p.Made() == 0 && p.Absent(kWhole));
        CHECK(r.Summary().find("EA's 2.0 update is kept; it needs the game's disc.") != std::string::npos);
        r = p.Drop({p.disc});
        CHECK(r.errors.empty() && r.update20.older && !r.update20.seen && r.update20.known);
        CHECK(r.update20.written == 8 && p.Made() == 4 && Refused(r));
    }
    {   // the disc was imported by a launcher that kept no old files, and the edition is there and locked
        Place p = place();
        p.Drop({p.disc});
        fs::remove_all(p.data + "/assets/update20");
        ImportReport r = p.Drop({p.update});
        // the whole file needs nothing old; for the others the disc has to come again
        CHECK(r.errors.empty() && r.update20.waiting && r.update20.written == 2 && p.Made() == 1 && p.Is(kWhole, New(kWhole)));
        r = p.Drop({p.disc});
        CHECK(r.errors.empty() && r.update20.written == 6 && p.Made() == 4);
    }
    {   // stopped by the player before anything is made: as if nothing had been dropped, and the next drop does it all
        Place p = place();
        {
            ImporterConfig cfg = p.Config();
            Importer* self = nullptr;
            cfg.sourceSupplement = [&](Source&, const std::atomic<bool>&) {
                self->Cancel();
                return SupplementResult{};
            };
            Importer imp(cfg);
            self = &imp;
            std::string err;
            CHECK(imp.Open(err));
            const ImportReport r = imp.Import({p.disc, p.update});
            CHECK(r.cancelled && r.update20.written == 0);
        }
        p.Sound();
        CHECK(p.Made() == 0 && !fs::exists(p.data + "/assets/update20"));
        const ImportReport r = p.Drop({p.disc, p.update});
        CHECK(r.errors.empty() && p.Made() == 4);
    }
    {   // stopped in the middle of the update's files by a write that fails: whole files only, and it can go on
        Place p = place();
        p.Drop({p.disc});
        const std::string inTheWay = p.Path(kEditionUsPc, kChanged[1]);
        Write(inTheWay + "/file", Bytes{1});
        p.edits.insert(inTheWay + "/file");
        ImportReport r = p.Drop({p.update});
        CHECK(r.aborted && Mentions(r.errors, "cannot write "));
        CHECK(p.Is(kWhole, New(kWhole)) && p.Is(kChanged[0], New(kChanged[0])) && p.Absent(kChanged[2]));
        CHECK(!fs::exists(p.Path(kEditionEurPc, kChanged[1])) || Read(p.Path(kEditionEurPc, kChanged[1])) == New(kChanged[1]));
        fs::remove_all(inTheWay);
        p.edits.clear();
        r = p.Drop({p.update});
        CHECK(r.errors.empty() && p.Made() == 4);
    }
    {   // a settings file the player changed stays; the old disc's own, left there by an earlier drop, is replaced
        Place p = place();
        p.Drop({p.disc});
        const std::string mine = p.Path(kEditionUsPc, kChanged[0]), old = p.Path(kEditionUsPc, kChanged[1]);
        const Bytes edit = rtpwriter::ToBytes("# my own settings\r\n");
        Write(mine, edit);
        Write(old, Old(kChanged[1]));
        // put among the kept old files under a name that is not its own, the edit is still no old file of a disc
        Write(p.data + "/assets/update20/old/" + std::string(64, '0') + "/" + kChanged[0], edit);
        p.edits = {mine, old};
        ImportReport r = p.Drop({p.update});
        CHECK(r.errors.empty() && Read(mine) == edit && Read(old) == New(kChanged[1]));
        CHECK(Read(p.Path(kEditionEurPc, kChanged[0])) == New(kChanged[0]));
        r = p.Drop({p.disc, p.update});
        CHECK(Read(mine) == edit);
    }
    {   // a broken update, another game's patch, and an update with one byte changed
        Place p = place();
        const Bytes good = TheUpdate().End();
        Write(p.root + "/cut/PATCH.RTP", Bytes(good.begin(), good.end() - 200));
        ImportReport r = p.Drop({p.disc, p.root + "/cut"});
        CHECK(!r.update20.seen && p.Made() == 0 && Mentions(r.errors, "PATCH.RTP: the patch file is damaged"));
        PatchFile other;
        other.Whole("data/high.sam", rtpwriter::ToBytes("another game's settings"));
        Write(p.root + "/other/PATCH.RTP", other.End());
        r = p.Drop({p.root + "/other"});
        CHECK(!r.update20.seen && !r.update20.known && r.errors.empty() && r.written == 0);
        Write(p.root + "/text/PATCH.RTP", rtpwriter::ToBytes("K* is how this text begins, and it is no patch"));
        r = p.Drop({p.root + "/text"});
        CHECK(!r.update20.seen && r.written == 0);
        // a byte of each part of the file in turn: what comes out is the right file or none (Sound looks at every one)
        for (size_t at = 40; at < good.size(); at += 211) {
            Bytes bad = good;
            bad[at] ^= 0x20;
            Write(p.root + "/bad/PATCH.RTP", bad);
            p.Drop({p.root + "/bad"});
            fs::remove_all(p.data + "/assets/update20/patch");
        }
        // names that lead out of the game's folder are names of nothing
        PatchFile out;
        out.Whole(kWhole, New(kWhole)).Whole("../../../escaped.txt", rtpwriter::ToBytes("out"))
            .Whole("/escaped.txt", rtpwriter::ToBytes("out")).Whole("data/../../escaped.txt", New("data/low.sam"));
        Write(p.root + "/out/PATCH.RTP", out.End());
        p.Drop({p.root + "/out"});
        for (const auto& e : fs::recursive_directory_iterator(p.root)) CHECK(e.path().filename() != "escaped.txt");
    }
    {   // what is kept is read back as untrusted
        Place p = place();
        p.Drop({p.update});
        for (const auto& e : fs::directory_iterator(p.data + "/assets/update20/patch")) {
            Bytes b = Read(e.path().string());
            b[b.size() / 2] ^= 1;
            Write(e.path().string(), b);
        }
        ImportReport r = p.Drop({p.disc});
        CHECK(!r.update20.known && p.Made() == 0 && r.errors.empty());
        size_t changed = 0;
        for (const auto& e : fs::recursive_directory_iterator(p.data + "/assets/update20/old"))
            if (e.is_regular_file() && e.path().filename() == "high.sam") Write(e.path().string(), New("data/low.sam")), ++changed;
        CHECK(changed == 1);
        r = p.Drop({p.update});
        CHECK(p.Made() == 3 && p.Absent(kChanged[0]) && r.update20.waiting);
        r = p.Drop({p.disc});
        CHECK(p.Made() == 4);
    }
    {   // a 2.0 disc needs no update, and a drop with only a few other versions is not called older
        Place p = place();
        for (const char* dest : {kWhole, kChanged[0], kChanged[1], kChanged[2]}) Write(p.disc + "/" + dest, New(dest));
        for (size_t i = 0; i < 7; ++i) fs::remove(p.disc + "/" + kOtherWads[i]);
        ImportReport r = p.Drop({p.disc});
        CHECK(!r.update20.older && !r.update20.seen && p.Made() == 4 && !fs::exists(p.data + "/assets/update20"));
        r = p.Drop({p.update});
        CHECK(r.update20.seen && r.update20.written == 0 && p.Made() == 4);
    }
    {   // one of the changed files as 2.0 has it: a 2.0 disc with others missing or damaged, however many they are
        const std::set<std::string> different(std::begin(kOtherWads), std::end(kOtherWads));
        CHECK(LooksOlderThan20(different, {}) && LooksOlderThan20(different, {kWhole}));
        CHECK(!LooksOlderThan20(different, {kWad}) && !LooksOlderThan20({kOtherWads[0], kOtherWads[1]}, {}));
    }
    {   // the old files go once nothing waits for them; the update stays. The game's own files cannot be here, so these
        // stand in by size alone, which is what the importer goes by at a start without its record of checked files.
        Place p = place();
        p.editions = kEditionUsPc;
        p.Drop({p.disc});
        CHECK(fs::exists(p.data + "/assets/update20/old"));
        for (const std::string& dest : Update20OldFiles()) {
            const ManifestRecord* rec = FindByDest(kEditionUsPc, dest.c_str());
            if (!rec) continue;
            Bytes stand = New(dest.c_str());
            if (stand.empty()) stand.assign(static_cast<size_t>(ManifestHashes()[rec->first_hash].size), 9);
            const std::string path = p.Path(kEditionUsPc, dest.c_str());
            Write(path, stand);
            p.edits.insert(path);
        }
        fs::remove(Importer(p.Config()).VerifiedPath());
        const ImportReport r = p.Drop({p.update});
        CHECK(r.errors.empty() && r.update20.seen && !r.update20.waiting);
        CHECK(!fs::exists(p.data + "/assets/update20/old") && fs::exists(p.data + "/assets/update20/patch"));
    }
    if (!failures) fs::remove_all(root);
    std::cout << "update20 import: " << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}

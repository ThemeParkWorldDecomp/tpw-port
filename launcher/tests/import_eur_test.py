#!/usr/bin/env python3
"""devtools/import_eur.py's check of the European folder: a file the launcher's manifest does not require may differ or be
missing, every other one may not. The tree is made up (each file holds its own path) and so are its hashes; the paths and
the manifest are the real ones. No disc and no game file."""
import contextlib
import hashlib
import importlib.util
import io
import os
import shutil
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, "..", "..", "devtools", "import_eur.py")
_spec = importlib.util.spec_from_file_location("import_eur", SCRIPT)
eur = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(eur)

failures = []


def expect(what, got, want):
    if got != want:
        failures.append(what)
        print("FAIL %s: got %r, want %r" % (what, got, want))


def put(top, rel, data):
    path = os.path.join(top, *rel.split("/"))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def drop(top, rel):
    os.remove(os.path.join(top, *rel.split("/")))


def main():
    # all of data/Init, and every tenth other file: enough of the folder, and quick to copy for each case
    paths = [rel for i, (rel, _) in enumerate(eur._expected()) if rel.startswith("data/Init/") or i % 10 == 0]
    eur.EXPECTED = "\n".join("%s  %s" % (hashlib.sha256(p.encode("utf-8")).hexdigest(), p) for p in paths)

    def folder(width):
        return [p for p in paths if p.startswith("data/Init/%s/" % width)]

    expect("the manifest is found", os.path.isfile(eur.MANIFEST), True)
    unread = folder(400) + folder(512)
    expect("the unread pictures", (len(folder(400)), len(folder(512))), (17, 17))
    top = tempfile.mkdtemp(prefix="import_eur_test-")
    try:
        good = os.path.join(top, "good")
        for p in paths:
            put(good, p, p.encode("utf-8"))

        def tree(change):
            game = os.path.join(top, "case")
            if os.path.isdir(game):
                shutil.rmtree(game)
            shutil.copytree(good, game)
            change(game)
            return game

        def bad(change):
            """check()'s answer, and the names it gave as not needed."""
            said = io.StringIO()
            with contextlib.redirect_stderr(said):
                got = eur.check(tree(change))
            return got, said.getvalue()

        def each(names, do):
            return lambda game: [do(game, p) for p in names]

        def differ(game, rel):
            put(game, rel, b"another pressing's")

        got, said = bad(lambda game: None)
        expect("the reference folder", (got, said), ([], ""))
        for width in (400, 512):
            for name, do in (("differ", differ), ("missing", drop)):
                got, said = bad(each(folder(width), do))
                expect("Init/%d %s" % (width, name), got, [])
                expect("Init/%d %s: said" % (width, name), (folder(width)[0] in said, said.partition(":")[2].partition(":")[0]),
                       (True, " not needed to play, but different from the list or missing (17)"))
        expect("Init/400 and 512 missing", bad(each(unread, drop))[0], [])
        expect("one of Init/400 missing", bad(each(folder(400)[:1], drop))[0], [])
        for width in (640, 800, 1024):
            expect("Init/%d missing" % width, bad(each(folder(width), drop))[0], folder(width))
        needed = "data/Init/640/legal.tga"
        expect("a needed file differs", bad(each([needed], differ))[0], [needed])
        expect("a needed file differs beside the unread ones", bad(each(unread + [needed], differ))[0], [needed])
        extra = "data/Init/400/Splash_Spanish.tga"
        expect("an extra file", bad(each([extra], differ))[0], [extra])

        # without the manifest every file is needed, as before
        manifest, eur.MANIFEST = eur.MANIFEST, os.path.join(top, "no manifest")
        expect("no manifest", bad(each(folder(400), drop))[0], folder(400))
        eur.MANIFEST = manifest

        # the import itself: a disc whose unread pictures differ is written, one that differs elsewhere is not
        work = os.path.join(top, "work")
        os.makedirs(os.path.join(work, eur.MAC_DEFAULT, "data"))
        eur.looks_like_eur = lambda iso: True
        eur.Iso = lambda iso: io.BytesIO()
        final = os.path.join(work, eur.EDITION, eur.GAME_FOLDER)
        for names, written in ((unread + [needed], False), (unread, True)):
            source = tree(each(names, differ))
            eur._write_tree = lambda iso, mac, data: shutil.copytree(os.path.join(source, "data"), data)
            try:
                with contextlib.redirect_stderr(io.StringIO()):
                    eur.build_eur("disc", work)
                done = True
            except eur.EurImportError as e:
                done = False
                expect("the message names the needed file only", (needed in str(e), "Init/400" in str(e)), (True, False))
            expect("imported" if written else "refused", (done, os.path.isdir(final)), (written, written))
            expect("no work folder left", [n for n in os.listdir(work) if n.startswith(".import_eur-")], [])
    finally:
        shutil.rmtree(top)
    print("import_eur: %s" % ("%d FAILED" % len(failures) if failures else "ok"))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())

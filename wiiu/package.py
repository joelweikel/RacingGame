"""Build a WUP Installer archive using a local OTP and a source build of NUSPacker."""
import hashlib
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import zipfile
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

root = Path(__file__).resolve().parents[1]
mode = sys.argv[3:]
if mode not in ([], ["--compat"], ["--test-id"]):
    raise SystemExit("Specify either --compat or --test-id, or omit both")
test_id = mode == ["--test-id"]
title_id = "0005000010524700" if test_id else "000500001F524700"
folder = "RacingGameTest" if test_id else "RacingGame"
build = root / "build/wiiu"
title = build / "title"
jdk = Path(sys.argv[2])
src = root / "build/nuspacker/src"
subprocess.run([sys.executable, root/"wiiu/title.py"], check=True)
subprocess.run([jdk/"javac.exe", "-d", build/"classes", "-sourcepath", src,
                root/"wiiu/Pack.java"], check=True)
with open(sys.argv[1], "rb") as otp:
    otp.seek(0xe0)
    common = otp.read(16)
if hashlib.sha1(common).hexdigest() != "6a0b87fc98b306ae3366f0e0a88d0b06a2813313":
    raise ValueError("Invalid Wii U OTP")

def decrypt(key, iv, data):
    cipher = Cipher(algorithms.AES(key), modes.CBC(iv.ljust(16, b"\0"))).decryptor()
    return cipher.update(data) + cipher.finalize()

def unpack_blocks(key, index, data):
    payload = bytearray()
    for number, pos in enumerate(range(0, len(data), 0x10000)):
        hashes = bytearray(decrypt(key, index, data[pos:pos+0x400]))
        hashes[1] ^= index[1]
        start = number % 16 * 20
        digest = hashes[start:start+20]
        block = decrypt(key, bytes(digest[:16]), data[pos+0x400:pos+0x10000])
        if hashlib.sha1(block).digest() != digest:
            raise ValueError("Bad content block")
        payload.extend(block)
    return payload

def verify_files(layout, contents):
    cos = ET.parse(layout/"code/cos.xml")
    permissions = {int(p.findtext("group")): int(p.findtext("mask"), 16)
                   for p in cos.find("permissions")}
    for group, name in [(11, "FS"), (13, "MCP"), (18, "ACP")]:
        if not permissions.get(group, 0):
            raise ValueError(f"Missing channel permission for {name}")
    fst = contents[0]
    unit, count = struct.unpack_from(">II", fst, 4)
    root_entry = 32 + 32*count
    entries = struct.unpack_from(">I", fst, root_entry+8)[0]
    names = root_entry + 16*entries
    required = {"code/app.xml", "code/cos.xml", "code/"+cos.findtext("argstr"),
                "meta/meta.xml", "meta/bootMovie.h264", "meta/bootSound.btsnd", "meta/bootLogoTex.tga",
                "meta/bootTvTex.tga", "meta/bootDrcTex.tga", "meta/iconTex.tga"}
    dirs = [(entries, "")]
    for i in range(1, entries):
        while i >= dirs[-1][0]:
            dirs.pop()
        tag, offset, length, flags, index = struct.unpack_from(">IIIHH", fst, root_entry+16*i)
        start = names + (tag & 0xffffff)
        name = dirs[-1][1] + fst[start:fst.index(b"\0", start)].decode()
        if tag & 0x01000000:
            dirs.append((length, name+"/"))
        elif name in required:
            pos = offset if flags & 4 else offset*unit
            if not length or contents[index][pos:pos+length] != (layout/name).read_bytes():
                raise ValueError("Wrong packed data for "+name)
            required.remove(name)
    if required:
        raise ValueError("Missing launch files: "+str(sorted(required)))

def verify(out, layout):
    ticket = (out/"title.tik").read_bytes()
    tmd = (out/"title.tmd").read_bytes()
    tid = bytes.fromhex(title_id)
    if ticket[0x1dc:0x1e4] != tid or tmd[0x18c:0x194] != tid:
        raise ValueError("Title ID mismatch")
    key = decrypt(common, tid, ticket[0x1bf:0x1cf])
    app = ET.parse(layout/"code/app.xml")
    meta = ET.parse(layout/"meta/meta.xml")
    if any(bytes.fromhex(xml.findtext("title_id")) != tid for xml in (app, meta)):
        raise ValueError("XML title ID mismatch")
    version = int.from_bytes(tmd[0x1dc:0x1de], "big")
    if version != int(app.findtext("title_version"), 16) or version != int(meta.findtext("title_version")):
        raise ValueError("Title version mismatch")
    contents = {}
    count = int.from_bytes(tmd[0x1de:0x1e0], "big")
    expected_h3 = {3, 4, 5, 7, 8}
    if count != 9:
        raise ValueError("Unexpected channel content count")
    for i in range(count):
        pos = 0xb04 + i*48
        entry = tmd[pos:pos+48]
        if struct.unpack_from(">IH", entry) != (i, i) or bool(entry[7] & 2) != (i in expected_h3):
            raise ValueError(f"Unexpected content ID, index or hash format in slot {i}")
        path = out/(entry[:4].hex()+".app")
        data = path.read_bytes()
        if len(data) != int.from_bytes(entry[8:16], "big"):
            raise ValueError("Wrong content size for "+path.name)
        if entry[7] & 2:
            check = path.with_suffix(".h3").read_bytes()
            contents[i] = unpack_blocks(key, entry[4:6], data)
        else:
            check = decrypt(key, entry[4:6], data)
            contents[i] = check
        if hashlib.sha1(check).digest() != entry[16:36]:
            raise ValueError("Hash mismatch for "+path.name)
    if not contents[0].startswith(b"FST\0") or not (out/"title.cert").stat().st_size:
        raise ValueError("Missing launch files or certificate")
    verify_files(layout, contents)
    print("Verified launch files, boot media and", count, "content records")

with tempfile.TemporaryDirectory(dir=build) as temp:
    out = Path(temp)/"RacingGame"
    layout = title
    archive = build/"RacingGame-WiiU.zip"
    pack_input = common
    if test_id:
        archive = build/"RacingGameTest-WiiU.zip"
    if mode == ["--compat"] or (test_id and archive.exists()):
        # An installed copy may retain the original ticket across a reinstall.
        with zipfile.ZipFile(archive) as original:
            ticket = original.read(f"install/{folder}/title.tik")
            tid = ticket[0x1dc:0x1e4]
            if tid != bytes.fromhex(title_id):
                raise ValueError("Unexpected original title ID")
            key = decrypt(common, tid, ticket[0x1bf:0x1cf])
            fst = original.read(f"install/{folder}/00000000.app")
            if not decrypt(key, b"", fst).startswith(b"FST\0"):
                raise ValueError("Original ticket does not match the package")
            pack_input += key
    if mode:
        archive = build/f"{folder}-WiiU-v4.zip"
        layout = Path(temp)/"title"
        shutil.copytree(title, layout)
        code = layout/"code"
        (code/"RacingGame.rpx").rename(code/"game.rpx")
        # Match the Homebrew Launcher channel's XML declaration and common save quota.
        for path in (code/"app.xml", code/"cos.xml", layout/"meta/meta.xml"):
            xml = ET.parse(path)
            if test_id and path.name != "cos.xml":
                xml.find("title_id").text = title_id
            if path.name == "cos.xml":
                xml.find("argstr").text = "game.rpx"
            elif path.name == "app.xml":
                xml.find("title_version").text = "0004"
            else:
                xml.find("title_version").text = "4"
                xml.find("common_save_size").text = "0000000001790000"
                if test_id:
                    xml.find("product_code").text = "WUP-P-RGTE"
                    for field in xml.getroot():
                        if field.tag.startswith(("longname_", "shortname_")):
                            field.text = "RacingGame Test"
            path.write_bytes(b'<?xml version="1.0" encoding="utf-8"?>\n' +
                             ET.tostring(xml.getroot(), encoding="utf-8", short_empty_elements=False))
    # NUSPacker logs keys, so discard its console streams entirely.
    subprocess.run([jdk/"java.exe", "-cp", build/"classes", "Pack", layout, out],
                   cwd=temp, input=pack_input, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True)
    verify(out, layout)
    with zipfile.ZipFile(archive,"w",zipfile.ZIP_DEFLATED) as bundle:
        for file in out.iterdir():
            bundle.write(file, f"install/{archive.stem if mode else folder}/{file.name}")

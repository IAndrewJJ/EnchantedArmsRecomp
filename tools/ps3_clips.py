"""Convert the verified US PS3 extra scenes with local tools. No network access."""
import hashlib
from pathlib import Path
import struct
import subprocess
import tempfile

CLIPS = {
    "en/movie05": "986b21fc8dbb8d64055fa186ffeff778fe28b835468aea473623772b36c2cbc5",
    "en/movie06": "23e62389ddc02f4f1024171da96379a1d87cd3e8be8fc192aa3cb2ba54768482",
    "jp/movie05": "57b283366e9e3354a2b12d16e58f3e218484df6273a5d9fa8932bc88648f00bf",
    "jp/movie06": "b891a6f84b36ac4ee857d81f0d636fc1203dc9d55e9dbeeb1454df3b1f66cfdd",
}
FFMPEG_SHA = "2ce797a0f88d7f067180338fb227f7b1928ea727bd9a4d7a1d022f7c52af71a3"


def checksum(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def extract_audio(data):
    # Private stream 1 contains four substream bytes per packet. Rewrap the
    # 48 kHz 5.1 ATRAC3+ frames in one OpenMG header for the decoder.
    if data[:8] != b"PAMF0041" or len(data) % 2048:
        raise ValueError("Unexpected PS3 movie header")
    raw = bytearray()
    for pos in range(2048, len(data), 2048):
        sector = data[pos:pos+2048]
        at = 14 + (sector[13] & 7)
        if sector[at:at+4] == b"\x00\x00\x01\xbd":
            end = at + 6 + int.from_bytes(sector[at+4:at+6], "big")
            start = at + 13 + sector[at+8]
            if not start <= end <= 2048:
                raise ValueError("Truncated PS3 audio packet")
            raw.extend(sector[start:end])
    if not raw or len(raw) % 1720:
        raise ValueError("Incomplete PS3 audio")
    oma = bytearray(96)
    oma[:8] = b"EA3\x01\x00\x60\xff\xff"
    oma[32:36] = b"\x01\x00\x54\xd5"
    for at in range(0, len(raw), 1720):
        if raw[at:at+4] != b"\x0f\xd0\x54\xd5":
            raise ValueError("Unsupported PS3 audio frame")
        oma.extend(raw[at+8:at+1720])
    return oma


def duration(data):
    return (int.from_bytes(data[92:98], "big") - int.from_bytes(data[86:92], "big")) / 90000


def wmv_seconds(header):
    index = header.index(bytes.fromhex("a1dcab8c47a9cf118ee400c00c205365"))
    return (struct.unpack_from("<Q", header, index+64)[0] / 1e7 -
            struct.unpack_from("<Q", header, index+80)[0] / 1000)


def convert(data, key, target, ffmpeg, encoder):
    if hashlib.sha256(data).hexdigest() != CLIPS[key]:
        raise ValueError("Unexpected PS3 movie data for " + key)
    if checksum(ffmpeg) != FFMPEG_SHA:
        raise ValueError("Unexpected local FFmpeg version")
    target.parent.mkdir(parents=True, exist_ok=True)
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    decode = [ffmpeg, "-nostdin", "-v", "error", "-xerror"]
    with tempfile.TemporaryDirectory(dir=target.parent) as work:
        pcm, video, encoded = (Path(work) / n for n in ("clip.pcm", "clip.mpg", "clip.wmv"))
        subprocess.run([*decode, "-f", "oma", "-i", "pipe:0", "-ac", "2", "-f", "s16le", pcm],
                       input=extract_audio(data), check=True, creationflags=flags)
        video.write_bytes(memoryview(data)[2048:])
        with subprocess.Popen([*decode, "-f", "mpeg", "-i", video, "-map", "0:v:0",
                               "-pix_fmt", "yuv420p", "-fps_mode", "passthrough", "-f", "rawvideo", "-"],
                              stdout=subprocess.PIPE, creationflags=flags) as source:
            try:
                subprocess.run([encoder, pcm, encoded], stdin=source.stdout, check=True, creationflags=flags)
            finally:
                source.stdout.close()
            if source.wait():
                raise ValueError("Video decode failed")
        with encoded.open("rb") as stream:
            seconds = wmv_seconds(stream.read(32768))
        if abs(seconds - duration(data)) > 0.20:
            raise ValueError("Movie timing check failed")
        subprocess.run([*decode, "-i", encoded, "-map", "0:v:0", "-map", "0:a:0", "-f", "null", "-"],
                       check=True, creationflags=flags)
        encoded.rename(target)
    return round(seconds, 3)

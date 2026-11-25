"""Bounded canonical WAV contract shared by upload, conversion and test seeding."""
import array
import hashlib
import math
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

RATE=16000
MAX_SAMPLES=80000
PEAK_LIMIT=16384
MAX_WAV=44+MAX_SAMPLES*2
MAX_MEDIA=16*1024*1024

class AudioError(ValueError):
    pass

class AudioTooLong(AudioError):
    pass

def header(samples):
    if not 1<=samples<=MAX_SAMPLES: raise AudioTooLong("Audio must contain1..80000 samples")
    return struct.pack("<4sI4s4sIHHIIHH4sI",b"RIFF",36+samples*2,b"WAVE",b"fmt ",16,1,1,RATE,RATE*2,2,16,b"data",samples*2)

def validate_wav(data):
    if not isinstance(data,bytes) or not 46<=len(data)<=MAX_WAV or (len(data)-44)%2:
        raise AudioError("Invalid WAV size")
    samples=(len(data)-44)//2
    if data[:44]!=header(samples): raise AudioError("Require canonical PCM16 mono16k WAV")
    pcm=array.array("h",data[44:])
    if sys.byteorder!="little": pcm.byteswap()
    peak=max(abs(x) for x in pcm)
    if peak>PEAK_LIMIT: raise AudioError("PCM exceeds validated playback peak")
    return dict(samples=samples,bytes=len(data),duration_ms=samples*1000//RATE,peak=peak,sha256=hashlib.sha256(data).hexdigest())

def canonical_pcm(raw):
    if not raw or len(raw)%2: raise AudioError("Invalid PCM")
    if len(raw)>MAX_SAMPLES*2: raise AudioTooLong("Reject audio longer than five seconds; no truncation")
    pcm=array.array("h",raw)
    if sys.byteorder!="little": pcm.byteswap()
    peak=max(abs(x) for x in pcm)
    if peak>PEAK_LIMIT:
        gain=PEAK_LIMIT/peak
        pcm=array.array("h",(max(-PEAK_LIMIT,min(PEAK_LIMIT,round(x*gain))) for x in pcm))
    if sys.byteorder!="little": pcm.byteswap()
    wav=header(len(pcm))+pcm.tobytes()
    validate_wav(wav)
    return wav

def synthetic_wav(seconds=1,peak=2048):
    samples=round(seconds*RATE)
    if not 0<peak<=PEAK_LIMIT: raise AudioError("Invalid test amplitude")
    fade=320
    raw=b"".join(struct.pack("<h",round(peak*math.sin(2*math.pi*440*n/RATE)*min(1,n/fade,(samples-1-n)/fade))) for n in range(samples))
    return canonical_pcm(raw)

def ffmpeg_executable():
    # Controlled wheel includes the executable; no PATH changes or shell calls.
    import imageio_ffmpeg
    return imageio_ffmpeg.get_ffmpeg_exe()

def _run(args,*,input_data=None):
    flags=subprocess.CREATE_NO_WINDOW if sys.platform=="win32" else 0
    try:
        p=subprocess.run([ffmpeg_executable(),"-hide_banner","-loglevel","error","-nostdin","-max_alloc","16777216",*args],
            input=input_data,stdout=subprocess.DEVNULL,stderr=subprocess.PIPE,timeout=20,creationflags=flags)
    except (subprocess.TimeoutExpired,OSError) as error:
        raise AudioError("Conversion timed out or unavailable") from error
    if p.returncode: raise AudioError("Invalid or unsupported audio; conversion rejected")

def to_whatsapp(wav):
    validate_wav(wav)
    with tempfile.TemporaryDirectory(prefix="kv-encode-") as folder:
        out=Path(folder)/"voice.ogg"
        _run(["-protocol_whitelist","pipe","-f","wav","-i","pipe:0","-map","0:a:0","-vn","-ac","1","-ar","48000",
              "-c:a","libopus","-b:a","24k","-application","voip","-f","ogg",str(out)],input_data=wav)
        data=out.read_bytes()
        if not data.startswith(b"OggS") or b"OpusHead" not in data[:256] or len(data)>MAX_MEDIA:
            raise AudioError("Encoder did not produce bounded Ogg/Opus")
        # Decode the result as a separate validation, including duration.
        from_whatsapp(data,"audio/ogg")
        return data

def from_whatsapp(data,mime):
    demux={"audio/ogg":"ogg","audio/mpeg":"mp3","audio/mp4":"mov","audio/aac":"aac","audio/amr":"amr"}
    kind=mime.split(";",1)[0].strip().lower()
    if kind not in demux or not data or len(data)>MAX_MEDIA: raise AudioError("Unsupported or excessive media")
    with tempfile.TemporaryDirectory(prefix="kv-decode-") as folder:
        out=Path(folder)/"bounded.pcm"
        # Decode at most slightly more than the accepted sample bound, then
        # REJECT an overlong result. Never silently deliver a truncated message.
        # Only pipe input is allowed; playlists/network/file references fail.
        _run(["-protocol_whitelist","pipe","-f",demux[kind],"-i","pipe:0","-map","0:a:0","-vn","-ac","1","-ar",str(RATE),
              "-c:a","pcm_s16le","-fs",str(MAX_SAMPLES*2+2),"-f","s16le",str(out)],input_data=data)
        if out.stat().st_size>MAX_SAMPLES*2: raise AudioTooLong("Audio exceeds five seconds; rejected without delivery")
        return canonical_pcm(out.read_bytes())

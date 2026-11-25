"""Short-lived serial session. No transcript/history/secret output; no resets."""
import re
import time
import serial

ANSI=re.compile(r"\x1b\[[0-?]*[ -/]*[@-~]")
class Console:
    def __init__(self,port):
        self.text=""; self.pending=b""; self.queries=0
        self.serial=serial.Serial(port=None,baudrate=115200,timeout=.1,write_timeout=3)
        self.serial.dtr=False; self.serial.rts=False; self.serial.port=port; self.serial.open()
    def read(self):
        raw=self.serial.read(max(1,self.serial.in_waiting))
        self.text+=raw.decode("utf-8",errors="replace")
        combined=self.pending+raw
        for _ in range(combined.count(b"\x1b[6n")):
            self.queries+=1; self.serial.write(b"\x1b[1;1R" if self.queries%2 else b"\x1b[1;80R")
        self.pending=combined[-3:]
    def send(self,line):
        start=len(self.text); self.serial.write(line.encode("utf-8")+b"\r"); self.serial.flush(); return start
    def wait(self,pattern,start,timeout=20):
        until=time.monotonic()+timeout
        while time.monotonic()<until:
            self.read(); found=re.search(pattern,ANSI.sub("",self.text[start:]))
            if found: return found
        raise TimeoutError("Device response not received; serial content omitted to protect secrets")
    def command(self,line,pattern,timeout=20):
        start=self.send(line); return self.wait(pattern,start,timeout)
    def close(self):
        self.serial.close(); self.text=""

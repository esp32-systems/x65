#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      machine.py
#       Purpose :   What belongs to the X65 in control.py.
#       Date :      27th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk) and claude.ai
#
# *******************************************************************************************
# *******************************************************************************************
#
#       control.py is the same in every emulator. The settings, and what they do, are at its start.
#
# *******************************************************************************************
# *******************************************************************************************

import time
from control import *

NAME = "the X65"
GREETING = "X65CONTROL"
HAS = "try turbo sound network profile regs load joy"
REGISTERS = [ "A","X","Y","S","D","DBR","P","E","PC" ]
REGISTER_ROW = 9
FLAGS = ("P","NVMXDIZC")
ADDRESS_DIGITS = 6
JOYSTICK = { "up":1,"down":2,"left":4,"right":8,"a":0x100,"b":0x200,"x":0x800,"y":0x1000,"l":0x4000,"r":0x8000,"select":0x40000,"start":0x80000 }
PLAYERS = { "1":"0","2":"1","3":"2","4":"3" }
START_WORD = "PROGRAM"
START_DIRECTORY = "/software/x65"
LOAD_AT = None

@Command("start [file | -]","what program is running, or start one that is on the storage","media",(0,1))
def Start(link,storage,words,args):
    name = Text(link.Command("PROGRAM",*[ Given(w) for w in words ],timeout = 60))
    if not words: print(name or "nothing")

@Command("serial [text]","send this to its serial port (\\n is return), and show what it has sent",words = (0,99))
def SerialCommand(link,storage,words,args):
    text = " ".join(words).replace("\\n","\r").encode("latin-1")
    got = bytes.fromhex(link.Command("SERIAL",*([ Hex(text) ] if text else [])))
    if text:
        time.sleep(0.2)
        got += bytes.fromhex(link.Command("SERIAL"))
    print(got.decode("latin-1").replace("\r",""))

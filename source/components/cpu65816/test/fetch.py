#
#		Downloads the first part of each of Tom Harte's 65816 single step test files
#		(https://github.com/SingleStepTests/65816, v1 : 256 opcodes, emulation and native
#		mode, 10000 tests a file) : the first BYTES of each, the complete tests in it, about
#		100 a file. Each becomes a line of a text file the harness reads :
#
#		name|pc s p a x y dbr d pbr e|address value ...|pc s p a x y dbr d pbr e|address value ...|cycles
#
import json,os,sys,urllib.request
BYTES = 160000
URL = "https://raw.githubusercontent.com/SingleStepTests/65816/{0}/v1/{1:02x}.{2}.json"
VERSION = sys.argv[2] if len(sys.argv) > 2 else "main"
out = sys.argv[1]
os.makedirs(out,exist_ok = True)
def state(s):
	regs = " ".join(str(s[k]) for k in ("pc","s","p","a","x","y","dbr","d","pbr","e"))
	ram = " ".join("%d %d" % (a,v) for a,v in s["ram"])
	return regs + "|" + ram
for op in range(256):
	for mode in "en":
		target = os.path.join(out,"%02x.%s.txt" % (op,mode))
		if os.path.exists(target): continue
		size = BYTES * (16 if op in (0x44,0x54) else 1)                            # (MVP / MVN : long tests)
		request = urllib.request.Request(URL.format(VERSION,op,mode),headers = { "Range":"bytes=0-%d" % (size-1) })
		text = urllib.request.urlopen(request).read().decode()
		lines = []
		for line in text.split("\n"):
			line = line.strip().lstrip("[").rstrip(",").rstrip("]")
			if not line.endswith("}"): continue
			try: t = json.loads(line)
			except json.JSONDecodeError: continue
			lines.append("%s|%s|%s|%d" % (t["name"],state(t["initial"]),state(t["final"]),len(t["cycles"])))
		open(target + ".new","w").write("\n".join(lines) + "\n")
		os.rename(target + ".new",target)
	print("%02x" % op,end = " ",flush = True)
print()

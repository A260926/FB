from pysubs2 import SSAFile

demo = "<SAMI><BODY><SYNC Start=1000><P>展厅开场<SYNC Start=1200><P>&nbsp;<SYNC Start=1800><P>下一幕"
subs = SSAFile.from_string(demo, format_="sami")
for ev in subs:
    print(ev.start, ev.end, repr(ev.plaintext))

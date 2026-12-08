import random, base64, os
random.seed(7)
def write(name, parts):
    open('.work/'+name,'w').write(''.join(parts))
# 1. base64 in-band: one stream, many message/data elements with large base64 text
b64 = base64.b64encode(bytes(random.getrandbits(8) for _ in range(1_800_000)).decode and b'' or os.urandom(1_800_000)).decode()
parts=["<?xml version='1.0'?>\n<stream:stream xmlns='jabber:client' xmlns:stream='http://etherx.jabber.org/streams'>\n"]
i=0
while i < len(b64):
    chunk=b64[i:i+4000]
    parts.append("<message to='u@x'><data>%s</data></message>\n" % chunk)
    i+=4000
parts.append("</stream:stream>\n")
write('bench_b64.xml', parts)
print('b64', os.path.getsize('.work/bench_b64.xml'))
# 2. chat: chinese/emoji text with entities and char refs
words=['服务器','消息','延迟','会话','测试','数据','日本語','naïve','roster','ok','presence','ping','stanza','hello','🐉','🚀','😀','€','Ωμέγα','𝄞']
ents=['&amp;','&quot;','&apos;','&lt;','&gt;','&#128512;','&#x1F680;','&#65;','&#x4E2D;']
parts=["<?xml version='1.0' encoding='UTF-8'?>\n<stream:stream xmlns='jabber:client' xmlns:stream='http://etherx.jabber.org/streams' xmlns:x='urn:xmpp:delay'>\n"]
while sum(len(p) for p in parts) < 4_500_000:
    text=' '.join(random.choice(words) if random.random()<0.7 else random.choice(ents) for _ in range(300))
    parts.append("<message to='u@例子.org/资源' id='m' type='chat' x:a0='%s'>\n<body>%s</body>\n<x:delay stamp='2026-12-08T10:00:00Z'>%s</x:delay>\n</message>\n" % (text,text,text))
parts.append("</stream:stream>\n")
write('bench_chat.xml', parts)
print('chat', os.path.getsize('.work/bench_chat.xml'))
# 3. short messages with many attrs
parts=["<?xml version='1.0' encoding='UTF-8'?>\n<stream:stream xmlns='jabber:client' xmlns:stream='http://etherx.jabber.org/streams' xmlns:x='urn:xmpp:delay'>\n"]
n=0
while sum(len(p) for p in parts) < 4_500_000:
    attrs=' '.join("x:a%d='v%d'"%(j,j) for j in range(12))
    parts.append("<message to='user%d@example.org/res' id='m%d' type='chat' from='a@b' %s><body>hi %d</body><thread>t%d</thread></message>\n"%(n,n,attrs,n,n))
    n+=1
parts.append("</stream:stream>\n")
write('bench_attrs.xml', parts)
print('attrs', os.path.getsize('.work/bench_attrs.xml'))

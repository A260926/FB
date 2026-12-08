import random, os
random.seed(9)
def write(name, body):
    open('.work/'+name,'w').write(body)
# attrs: 16 attrs vs 4 attrs, same text
for nattr in (0,4,12):
    parts=["<?xml version='1.0' encoding='UTF-8'?>\n<stream:stream xmlns='jabber:client' xmlns:stream='http://etherx.jabber.org/streams' xmlns:x='urn:xmpp:delay'>\n"]
    n=0
    base=len(''.join(parts))
    while base<4_500_000:
        attrs=' '.join("x:a%d='v%d'"%(j,j) for j in range(nattr))
        s="<message to='user%d@example.org/res' id='m%d' type='chat' from='a@b' %s><body>hi %d</body><thread>t%d</thread></message>\n"%(n,n,attrs,n,n)
        parts.append(s); base+=len(s); n+=1
    parts.append("</stream:stream>\n")
    write('attr%d.xml'%nattr, ''.join(parts))
    print('attr%d'%nattr, os.path.getsize('.work/attr%d.xml'%nattr))
# chat variants: ascii entities, cjk no entities, cjk entities
words_ascii=['roster','ok','presence','ping','stanza','hello','naive']
entities=['&amp;','&quot;','&apos;','&lt;','&gt;','&#128512;','&#x1F680;','&#65;','&#x4E2D;']
words_cjk=['服务器','消息','延迟','会话','测试','数据','日本語','naïve','🐉','🚀','😀','€','Ωμέγα','𝄞']
def chat(name, wordfun, entfun, target=6_100_000):
    parts=["<?xml version='1.0' encoding='UTF-8'?>\n<stream:stream xmlns='jabber:client' xmlns:stream='http://etherx.jabber.org/streams' xmlns:x='urn:xmpp:delay'>\n"]
    n=0; base=len(''.join(parts))
    while base<target:
        text=' '.join(wordfun() for _ in range(300))
        s="<message to='u@example.org/res' id='m' type='chat' x:a0='%s'>\n<body>%s</body>\n<x:delay stamp='2026-12-08T10:00:00Z'>%s</x:delay>\n</message>\n"%(text,text,text)
        parts.append(s); base+=len(s); n+=1
    parts.append("</stream:stream>\n")
    write(name, ''.join(parts)); print(name, os.path.getsize('.work/'+name))
chat('chat_ascii_plain.xml', lambda: random.choice(words_ascii), None)
chat('chat_ascii_ent.xml', lambda: random.choice(words_ascii) if random.random()<0.7 else random.choice(entities), None)
chat('chat_cjk_plain.xml', lambda: random.choice(words_cjk), None)
chat('chat_cjk_ent.xml', lambda: random.choice(words_cjk) if random.random()<0.7 else random.choice(entities), None)

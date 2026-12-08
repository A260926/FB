p='examples/bench_sink.rs'
s=open(p).read()
s=s.replace('for _ev in &mut parser { events+=1; std::hint::black_box(&_ev); }',
'''while let Some(_ev) = parser.next() { events+=1; use xml::Event::*;
            match _ev { Ok(ElementStart(t))=>{std::hint::black_box(&t.name); std::hint::black_box(&t.ns); std::hint::black_box(&t.prefix); std::hint::black_box(&t.attributes);},
                       Ok(ElementEnd(t))=>{std::hint::black_box(&t.name); std::hint::black_box(&t.ns); std::hint::black_box(&t.prefix);},
                       Ok(Characters(s))|Ok(CDATA(s))|Ok(Comment(s))|Ok(PI(s))=>{std::hint::black_box(&s);},
                       Err(e)=>{std::hint::black_box(&e);} } }''')
open(p,'w').write(s)

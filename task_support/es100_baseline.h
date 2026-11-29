#ifndef ES100_BASELINE_H
#define ES100_BASELINE_H
// Host-float execution of the documented baseline subset, NOT GPU precision emulation.
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
namespace es100_baseline {
inline void require(bool ok, const std::string& why) {
    if (!ok) throw std::runtime_error("ES100 subset: " + why);
}
struct Value {
    std::vector<float> c;
    Value() {}
    explicit Value(float x): c(1,x) {}
};
struct Slot { int width; Value value; bool initialized; };
struct Function {
    int width;
    std::vector<std::string> names;
    std::vector<int> widths;
    std::vector<std::string> body;
};
inline int width(const std::string& t) {
    if(t=="void") return 0;
    if(t=="float") return 1;
    if(t=="vec2") return 2;
    if(t=="vec3") return 3;
    if(t=="vec4") return 4;
    return -1;
}
inline bool identifier(const std::string& s) {
    return !s.empty() && (std::isalpha(static_cast<unsigned char>(s[0])) || s[0]=='_');
}
inline std::vector<std::string> lex(const std::string& s) {
    std::vector<std::string> out;
    for(size_t i=0;i<s.size();) {
        unsigned char ch=s[i];
        if(std::isspace(ch)) {++i;continue;}
        if(ch=='#') {
            // Only the generator's standalone '#line <decimal>' directive is ignored.
            require(i==0 || s[i-1]=='\n',"directive position");
            size_t end=s.find('\n',i); if(end==std::string::npos) end=s.size();
            std::string line=s.substr(i,end-i); size_t p=5;
            require(line.substr(0,5)=="#line" && p<line.size() && line[p]==' ',"directive");
            while(p<line.size() && line[p]==' ') ++p;
            size_t first=p; while(p<line.size() && std::isdigit(static_cast<unsigned char>(line[p]))) ++p;
            require(p>first,"line number");
            while(p<line.size() && (line[p]==' ' || line[p]=='\r')) ++p;
            require(p==line.size(),"directive suffix"); i=end;continue;
        }
        size_t start=i;
        if(std::isalpha(ch) || ch=='_') {
            while(i<s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i]=='_')) ++i;
        } else if(std::isdigit(ch) || (ch=='.' && i+1<s.size() && std::isdigit(static_cast<unsigned char>(s[i+1])))) {
            // strtof must consume the entire token later; prohibit nondecimal/nonfinite literals.
            while(i<s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i]=='.')) ++i;
            if(i<s.size() && (s[i]=='e' || s[i]=='E')) {
                ++i; if(i<s.size() && (s[i]=='+' || s[i]=='-')) ++i;
                while(i<s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
            }
        } else {
            require(std::string("(){}[],;=.+-*/").find(ch)!=std::string::npos,"unsupported character"); ++i;
        }
        out.push_back(s.substr(start,i-start));
    }
    return out;
}
struct Cursor {
    const std::vector<std::string>& t; size_t p=0;
    explicit Cursor(const std::vector<std::string>& tokens): t(tokens) {}
    std::string peek() const { return p<t.size()?t[p]:""; }
    std::string take() { require(p<t.size(),"unexpected end"); return t[p++]; }
    bool accept(const std::string& s) { if(peek()!=s)return false; ++p;return true; }
    void expect(const std::string& s) {require(accept(s),"expected '"+s+"', got '"+peek()+"'");}
    int type() {
        if(peek()=="highp" || peek()=="mediump" || peek()=="lowp") take();
        int w=width(take()); require(w>=0,"unsupported type");return w;
    }
    std::string name() {std::string n=take();require(identifier(n) && width(n)<0,"identifier");return n;}
};
class Program {
    std::map<std::string,Slot> globals;
    std::map<std::string,Function> functions;
    std::set<std::string> active,visited;
    Value color; bool wrote=false;
    typedef std::map<std::string,Slot> Env;
    Slot& slot(Env& env,const std::string& name) {
        auto l=env.find(name); if(l!=env.end())return l->second;
        auto g=globals.find(name);require(g!=globals.end(),"unknown variable "+name);return g->second;
    }
    Value checked(Value v,int w) {
        require(static_cast<int>(v.c.size())==w,"value width");
        for(float x:v.c)require(std::isfinite(x),"nonfinite result"); return v;
    }
    Value primary(Cursor& c,Env& env) {
        Value v;
        if(c.accept("(")) {v=expr(c,env);c.expect(")");}
        else if(c.accept("-")) {v=primary(c,env);for(float& x:v.c)x=-x;return v;}
        else if(c.accept("+")) return primary(c,env);
        else {
            std::string t=c.take();
            if(identifier(t)) {
                if(c.accept("(")) {
                    std::vector<Value> args;
                    if(!c.accept(")")) {do {args.push_back(expr(c,env));}while(c.accept(","));c.expect(")");}
                    int w=width(t);
                    if(w>0) {
                        for(const Value& a:args)v.c.insert(v.c.end(),a.c.begin(),a.c.end());
                        if(w>1 && v.c.size()==1){float scalar=v.c[0];v.c.resize(w,scalar);}
                        v=checked(v,w);
                    } else v=call(t,args);
                } else {Slot& s=slot(env,t);require(s.initialized,"uninitialized "+t);v=s.value;}
            } else {
                char* end=nullptr; float x=std::strtof(t.c_str(),&end);
                require(end!=t.c_str() && *end=='\0' && std::isfinite(x),"decimal literal");v=Value(x);
            }
        }
        while(c.accept(".")) {
            std::string sw=c.take();Value result;
            require(!sw.empty() && sw.size()<=4,"swizzle width");
            for(char ch:sw) {
                size_t i=std::string("xyzw").find(ch);
                require(i<v.c.size(),"swizzle component");result.c.push_back(v.c[i]);
            }
            v=result;
        }
        return v;
    }
    Value binary(Value a,Value b,const std::string& op) {
        size_t n=a.c.size()>b.c.size()?a.c.size():b.c.size();
        require(!a.c.empty() && !b.c.empty() && (a.c.size()==b.c.size() || a.c.size()==1 || b.c.size()==1),"arithmetic width");
        Value v;
        for(size_t i=0;i<n;++i) {
            float x=a.c[a.c.size()==1?0:i],y=b.c[b.c.size()==1?0:i];
            require(op!="/" || y!=0,"division by zero");
            v.c.push_back(op=="+"?x+y:op=="-"?x-y:op=="*"?x*y:x/y);
        }
        return checked(v,static_cast<int>(n));
    }
    Value product(Cursor& c,Env& env) {
        Value v=primary(c,env);
        while(c.peek()=="*" || c.peek()=="/") {std::string op=c.take();Value b=primary(c,env);v=binary(v,b,op);}return v;
    }
    Value expr(Cursor& c,Env& env) {
        Value v=product(c,env);
        while(c.peek()=="+" || c.peek()=="-") {std::string op=c.take();Value b=product(c,env);v=binary(v,b,op);}return v;
    }
    Value call(const std::string& name,const std::vector<Value>& args) {
        auto f=functions.find(name);require(f!=functions.end(),"unsupported call "+name);
        require(active.insert(name).second,"recursion");visited.insert(name);
        const Function& fn=f->second;require(args.size()==fn.names.size(),"argument count");Env env;
        for(size_t i=0;i<args.size();++i)env.emplace(fn.names[i],Slot{fn.widths[i],checked(args[i],fn.widths[i]),true});
        Cursor c(fn.body);Value result;bool returned=false;
        while(!c.peek().empty()) {
            require(!returned,"statements after return");
            if(c.accept("return")) {result=checked(expr(c,env),fn.width);c.expect(";");returned=true;}
            else if(width(c.peek())>0 || c.peek()=="highp" || c.peek()=="mediump" || c.peek()=="lowp") {
                int w=c.type();require(w>0,"local type");std::string n=c.name();
                require(!env.count(n) && !globals.count(n),"shadow/duplicate declaration");
                Slot s{w,Value(),false};if(c.accept("=")){s.value=checked(expr(c,env),w);s.initialized=true;}
                env.emplace(n,s);c.expect(";");
            } else {
                std::string n=c.name();
                if(n=="gl_FragData") {
                    require(name=="main" && !wrote,"fragment output write");c.expect("[");c.expect("0");c.expect("]");c.expect("=");
                    color=checked(expr(c,env),4);wrote=true;
                } else {
                    require(env.count(n),"only local variables may be assigned");c.expect("=");Value v=expr(c,env);
                    Slot& s=slot(env,n);s.value=checked(v,s.width);s.initialized=true;
                }
                c.expect(";");
            }
        }
        require(fn.width==0 || returned,"missing return");active.erase(name);return result;
    }
public:
    std::map<std::string,int> uniforms,varyings;
    explicit Program(const std::string& source) {
        auto tokens=lex(source);Cursor c(tokens);
        while(!c.peek().empty()) {
            std::string kind;
            if(c.peek()=="uniform" || c.peek()=="varying")kind=c.take();
            int w=c.type();std::string n=c.name();
            require(!globals.count(n) && !functions.count(n) && n!="gl_FragData","duplicate/reserved name");
            if(!kind.empty()) {
                require(w>0,"global type");c.expect(";");globals.emplace(n,Slot{w,Value(),false});
                (kind=="uniform"?uniforms:varyings).emplace(n,w);
            } else {
                Function fn;fn.width=w;c.expect("(");
                if(!c.accept(")")) {
                    do {
                        c.expect("in");int pw=c.type();require(pw>0,"parameter type");std::string pn=c.name();
                        for(const auto& old:fn.names)require(old!=pn,"duplicate parameter");
                        require(!globals.count(pn),"parameter shadow");fn.names.push_back(pn);fn.widths.push_back(pw);
                    } while(c.accept(","));c.expect(")");
                }
                c.expect("{");while(c.peek()!="}"){require(!c.peek().empty() && c.peek()!="{","nested/unterminated body");fn.body.push_back(c.take());}
                c.expect("}");functions.emplace(n,fn);
            }
        }
        for(const auto& fn:functions)for(const auto& param:fn.second.names)
            require(!globals.count(param),"parameter shadow");
        auto main=functions.find("main");require(main!=functions.end() && main->second.width==0 && main->second.names.empty(),"void main()");
    }
    Value run(const std::map<std::string,Value>& inputs) {
        require(inputs.size()==globals.size(),"input count");
        for(auto& pair:globals) {
            auto input=inputs.find(pair.first);require(input!=inputs.end(),"missing input "+pair.first);
            pair.second.value=checked(input->second,pair.second.width);pair.second.initialized=true;
        }
        active.clear();visited.clear();wrote=false;call("main",{});
        require(wrote && visited.size()==functions.size(),"missing output or unexecuted function");return color;
    }
};
}
#endif

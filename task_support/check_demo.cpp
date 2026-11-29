#include <cmath>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <vector>
#include <stdexcept>

static void need(bool condition) {
    if (!condition) throw std::runtime_error("invalid current demo output");
}
static std::vector<int> image(const std::string& path) {
    std::ifstream in(path);
    std::string magic, extra;
    int w=0,h=0,maxval=0;
    need(bool(in >> magic >> w >> h >> maxval));
    need(magic=="P3" && w==64 && h==48 && maxval==255);
    std::vector<int> data(64*48*3);
    std::set<int> values;
    for (auto& value:data) {
        need(bool(in >> value));
        need(value>=0 && value<=255);
        values.insert(value);
    }
    need(!(in >> extra));
    need(values.size()>=4);
    return data;
}
int main(int argc,char** argv) {
    try {
        need(argc==2);
        std::string dir=argv[1];
        auto before=image(dir+"/before.ppm");
        auto after=image(dir+"/after.ppm");
        size_t different=0;
        for(size_t k=0;k<before.size();++k) different+=before[k]!=after[k];
        need(different>=30);
        std::ifstream fit(dir+"/fit.txt");
        double initial=0,final=0;
        std::string extra;
        need(bool(fit >> initial >> final));
        need(!(fit >> extra));
        need(std::isfinite(initial) && std::isfinite(final));
        need(initial>0 && final>=0 && final<.9*initial);
        std::cout<<"WAVE_DEMO_COMPLETE changed_channels="<<different
                 <<" initial_loss="<<initial<<" final_loss="<<final<<"\n";
        return 0;
    } catch(const std::exception& ex) {
        std::cerr<<ex.what()<<"\n";
        return 1;
    }
}

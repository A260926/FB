#include "nanoflann.hpp"
#include <array>
#include <chrono>
#include <iostream>
#include <vector>

struct Cloud {
    std::vector<std::array<double,2>> points;
    size_t kdtree_get_point_count() const { return points.size(); }
    double kdtree_get_pt(size_t i,size_t axis) const { return points[i][axis]; }
    template<class Packet> bool kdtree_get_bbox(Packet&) const { return false; }
};
using Metric=nanoflann::L2_Simple_Adaptor<double,Cloud>;
using Tree=nanoflann::KDTreeSingleIndexAdaptor<Metric,Cloud,2>;

int main(){
    Cloud cloud;
    for(int i=0;i<36;++i) cloud.points.push_back({0,0});
    Tree duplicated(2, cloud, {5});
    std::array<uint32_t, 5> ix{};
    std::array<double, 5> d{};
    const double origin[]{0,0};
    const auto returned = duplicated.knnSearch(origin, ix.size(), ix.data(), d.data());
    std::cout << "tie count " << returned << " indices";
    for(auto i:ix) std::cout << ' ' << i;
    std::cout << '\n';

    cloud.points.clear();
    for(int j=0;j<64;++j) for(int i=0;i<80;++i)
        cloud.points.push_back({double(i),double(j)});
    Tree mesh(2, cloud, {12});
    std::vector<uint32_t> indices(640);
    std::vector<double> distances(640);
    const auto start=std::chrono::steady_clock::now();
    size_t total=0;
    for(int i=0;i<180;++i){
        const double query[]{(i*13%80)+0.125,(i*7%64)+0.375};
        total += mesh.knnSearch(query, indices.size(), indices.data(), distances.data());
    }
    std::cout << "batch neighbors " << total << " elapsed "
              << std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()
              << " s\n";
}

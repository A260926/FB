#include <cstdio>
#include <cstddef>
#include <vector>
#include <limits>
template<int D> struct node { double lo[D],hi[D],minmass; int left,right,parent,dim; double splitval; int nitems; unsigned char empty; int items[17]; };
int main(){ printf("node2=%zu node3=%zu\n",sizeof(node<2>),sizeof(node<3>)); }

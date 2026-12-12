#include "FiniteDifference2D.hpp"
#include <iomanip>
#include <iostream>

int main() {
    namespace h=heat2d;
    h::mesh::StructuredMesh2D mesh(0.,1.,0.,2.,8,11);
    double alphaCalls=0;
    auto alpha=[&](double x,double y) { ++alphaCalls; return 2.0+0.6*x+0.4*y; };
    auto u=[](double x,double y) { return 3.0+0.7*x-1.3*y; };
    auto top=[&](double x,double y,double) { return u(x,y); };
    auto source=[](double,double,double) { return 0.1; };
    h::bc::BoundaryConditions bc;
    bc["Top"]=std::make_shared<h::bc::DirichletBoundaryCondition>(top);
    bc["Bottom"]=std::make_shared<h::bc::NeumannBoundaryCondition>([](double,double,double){return 1.3;});
    bc["Left"]=std::make_shared<h::bc::NeumannBoundaryCondition>([](double,double,double){return -0.7;});
    bc["Right"]=std::make_shared<h::bc::NeumannBoundaryCondition>([](double,double,double){return 0.7;});
    h::solver::FiniteDifference2D fd(alpha,mesh,bc,source);
    fd.discretize();
    alphaCalls=0;
    fd.updateRHS();
    Eigen::VectorXd residual=fd.getMatrixK()*fd.reduce(u)+fd.getVector();
    std::cout << std::setprecision(10) << "residual_inf=" << residual.cwiseAbs().maxCoeff()
              << " rhs_diffusivity_calls=" << alphaCalls << '\n';
}

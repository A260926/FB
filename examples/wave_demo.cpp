#include "methods.h"
#include <cmath>
#include <iomanip>

Settings s;
bool PAUSA = false;
double areaTubo(double x) {
    const double z = 2*x/s.L - 1;
    return s.Amin + (s.Amax - s.Amin)*z*z;
}

int main() {
    s.N_nodos = 73;
    s.delta_x = 1.0/(s.N_nodos - 1);
    s.L = 1;
    s.CFL = .32;
    s.Amin = 1;
    s.Amax = 1.6;
    s.N_puntos_definidos = 1;
    s.nodos_definidos = {0, s.N_nodos - 1};
    s.P = {113000, 113000};
    s.T = {304, 304};
    s.v = {-172, -172};
    s.rho = {s.P[0]/(R*s.T[0]), s.P[1]/(R*s.T[1])};
    Malla mesh(s);
    Frontera left(true, s, true), right(false, s, true);
    mesh.inicializar();
    mesh.calcularNodos(left, right, METHOD::MACCORMACK);
    double expected = s.CFL*s.delta_x/(std::sqrt(Gamma*R*s.T[0]) + std::abs(s.v[0]));
    std::cout << std::setprecision(10)
              << "reverse_flow_step=" << mesh.tiempoTrans()
              << " characteristic_step=" << expected << '\n';
}

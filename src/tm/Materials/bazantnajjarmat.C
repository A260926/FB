/*
 *
 *                 #####    #####   ######  ######  ###   ###
 *               ##   ##  ##   ##  ##      ##      ## ### ##
 *              ##   ##  ##   ##  ####    ####    ##  #  ##
 *             ##   ##  ##   ##  ##      ##      ##     ##
 *            ##   ##  ##   ##  ##      ##      ##     ##
 *            #####    #####   ##      ######  ##     ##
 *
 *
 *             OOFEM : Object Oriented Finite Element Code
 *
 *               Copyright (C) 1993 - 2025   Borek Patzak
 *
 *
 *
 *       Czech Technical University, Faculty of Civil Engineering,
 *   Department of Structural Mechanics, 166 29 Prague, Czech Republic
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2.1 of the License, or (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#include "tm/Materials/bazantnajjarmat.h"
#include "gausspoint.h"
#include "mathfem.h"
#include "classfactory.h"

namespace oofem {
REGISTER_Material(BazantNajjarMoistureTransferMaterial);

void
BazantNajjarMoistureTransferMaterial :: initializeFrom(const std::shared_ptr<InputRecord> &ir)
{
    IsotropicMoistureTransferMaterial :: initializeFrom(ir);

    IR_GIVE_FIELD(ir, C1, _IFT_BazantNajjarMoistureTransferMaterial_c1);
    IR_GIVE_FIELD(ir, n, _IFT_BazantNajjarMoistureTransferMaterial_n);
    IR_GIVE_FIELD(ir, alpha0, _IFT_BazantNajjarMoistureTransferMaterial_alpha0);
    IR_GIVE_FIELD(ir, hC, _IFT_BazantNajjarMoistureTransferMaterial_hc);

    this->moistureCapacity = 1.;
    IR_GIVE_OPTIONAL_FIELD(ir, moistureCapacity, _IFT_BazantNajjarMoistureTransferMaterial_capa);
}


double
BazantNajjarMoistureTransferMaterial :: giveMoistureCapacity(GaussPoint *gp, TimeStep *tStep) const
{
    return this->moistureCapacity;
}

double
BazantNajjarMoistureTransferMaterial :: givePermeability(GaussPoint *gp, TimeStep *tStep) const
{
    double humidity = clamp(this->giveHumidity(gp, VM_Total), 0., 1.);
    return C1 * ( alpha0 + ( 1. - alpha0 ) / ( 1. + pow( ( 1. - humidity ) / ( 1. - hC ), n ) ) );
}

double
BazantNajjarMoistureTransferMaterial :: giveCoefficientDerivative(GaussPoint *gp, TimeStep *tStep) const
{
    // dD/dh of  D(h) = C1 * ( alpha0 + (1-alpha0) / (1 + r^n) ),
    // with r = (1-h)/(1-hC):
    // dD/dh = C1*(1-alpha0) * n * r^n / ( (1-h) * (1+r^n)^2 )
    double humidity = clamp(this->giveHumidity(gp, VM_Total), 0., 1.);
    if ( humidity >= 1.0 ) {
        // The curve saturates with a zero slope at h = 1 for n > 1.
        return 0.;
    }

    double r = ( 1. - humidity ) / ( 1. - hC );
    double rn = pow(r, n);
    double onePlusRn = 1. + rn;
    return C1 * ( 1. - alpha0 ) * n * rn / ( ( 1. - humidity ) * onePlusRn * onePlusRn );
}

double
BazantNajjarMoistureTransferMaterial :: giveHumidity(GaussPoint *gp, ValueModeType mode) const
{
    auto field = static_cast< TransportMaterialStatus * >( giveStatus(gp) )->giveTempField();
    if ( ( field > 1.0 ) || ( field < 0.0 ) ) {
         OOFEM_WARNING("Relative humidity %.5f is out of range 0.0 - 1.0", field );
    }
    return field;
}
} // end namespace oofem

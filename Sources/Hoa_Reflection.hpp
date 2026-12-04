/*
// Copyright (c) 2012-2017 CICM - Universite Paris 8 - Labex Arts H2H.
// Authors :
// 2012: Pierre Guillot, Eliott Paris & Julien Colafrancesco.
// 2012-2015: Pierre Guillot & Eliott Paris.
// 2015: Pierre Guillot & Eliott Paris & Thomas Le Meur (Light version)
// 2016-2017: Pierre Guillot.
// For information on usage and redistribution, and for a DISCLAIMER OF ALL
// WARRANTIES, see the file, "LICENSE.txt," in this distribution.
*/

#pragma once

#include <cstddef>

namespace hoa
{
    //! @brief The parameters of a single directional 3D reflection.
    //! @details The reflection turns the ambisonic field f into the spherical L2
    //! projection of r(u) f(R^-1 u) truncated to the processor order.
    //! - rotation is the unit quaternion (w, x, y, z) of the active rotation R,
    //! - direction is the Cartesian unit direction v,
    //! - mask is the polynomial r(u) = b0 + b1 dot(v,u) + b2 dot(v,u)^2.
    //! A finite non-zero rotation and direction are normalized at submission.
    struct ReflectionParameters
    {
        double rotation[4];  /*!< w, x, y, z of the active rotation quaternion. */
        double direction[3]; /*!< Cartesian unit direction v (normalized on submit). */
        double mask[3];      /*!< b0, b1, b2 of the directional absorption polynomial. */
    };

    //! @brief A directional, order-truncated 3D sound-field reflection processor.
    //! @details The processor consumes ACN/SN3D signals produced by an
    //! Encoder<Hoa3d, double> and keeps a per-degree feedback delay line. Each frame
    //! the wet signal is the delayed history z, then the history is written exactly
    //! once as s = x + g A z, where A is the projected directional reflection
    //! operator and 0 <= g < 1. Parameter preparation (spherical integration and
    //! validation) is performed in submit(); process() never allocates, frees
    //! memory or integrates.
    class Reflection3d
    {
    public:

        //! @brief Constructor.
        //! @param order          The ambisonic order, between 1 and 5 included.
        //! @param degree_delays  An array of order+1 positive per-degree delays.
        //! @param feedback       The feedback gain g, with 0 <= g < 1.
        Reflection3d(size_t order, const size_t* degree_delays, double feedback);

        //! @brief Destructor.
        ~Reflection3d();

        Reflection3d(const Reflection3d&) = delete;
        Reflection3d& operator=(const Reflection3d&) = delete;

        //! @brief Submits a new independently owned reflection parameter set.
        //! @details The spherical operator is prepared immediately (this is the only
        //! stage allowed to validate parameters and integrate). Invalid parameters,
        //! or a submission while a transition is running, return false and leave the
        //! playing state untouched.
        //! @param params            The new reflection parameters.
        //! @param transition_frames The cross-fade length F in frames (0 = immediate).
        //! @return true on success, false otherwise.
        bool submit(const ReflectionParameters& params, size_t transition_frames);

        //! @brief Processes interleaved frames and writes the pure wet signal.
        //! @details Frames are interleaved, each frame holds (order+1)^2 channels.
        //! In-place processing (the two pointers aliasing) is supported. A zero-frame
        //! call does not advance the state and accepts null pointers.
        //! @param interleaved_input The interleaved dry input x.
        //! @param interleaved_wet   The interleaved pure wet output z.
        //! @param frames            The number of frames.
        void process(const double* interleaved_input,
                     double* interleaved_wet,
                     size_t frames);

        //! @brief Clears the delay histories.
        //! @details The final target reflection parameters are retained.
        void reset();

        //! @brief Returns the weighted energy stored in all delay histories.
        //! @details The energy is sum_a (1/(2 l_a + 1)) sum_s s_a^2, matching the
        //! SN3D per-degree energy measure used to prove feedback contraction.
        //! Supplementary read-only inspection; not part of the processing contract.
        double getHistoryEnergy() const noexcept;

        //! @brief Returns the active reflection matrix (row-major, N*N, read only).
        //! @details The entry (a, b) maps input harmonic b to output harmonic a.
        //! Supplementary read-only inspection; not part of the processing contract.
        const double* getCurrentOperator() const noexcept;

    private:

        struct Impl;
        Impl* m_impl;
    };
}

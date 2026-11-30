/*
// Copyright (c) 2012-2017 CICM - Universite Paris 8 - Labex Arts H2H.
// Authors :
// 2012: Pierre Guillot, Eliott Paris & Julien Colafrancesco.
// 2012-2015: Pierre Guillot & Eliott Paris.
// 2015: Thomas Le Meur (Light version)
// 2016-2017: Pierre Guillot.
// For information on usage and redistribution, and for a DISCLAIMER OF ALL
// WARRANTIES, see the file, "LICENSE.txt" in this distribution.
*/

#pragma once

#include <cstddef>
#include <vector>

namespace hoa
{
    //! @brief The parameters of one directional 3D reflection.
    //! @details The reflection turns a field f into the spherical L2 projection
    //! of \f$r(u)\,f(R^{-1}u)\f$ where R is the active rotation carried by the
    //! unit quaternion rotation (w, x, y, z) and
    //! \f$r(u) = b_0 + b_1 (v\cdot u) + b_2 (v\cdot u)^2\f$.
    //! The quaternion and the direction only need to be finite and non zero:
    //! they are normalized during the preparation.
    struct ReflectionParameters
    {
        double rotation[4];  //!< w, x, y, z of the active rotation quaternion.
        double direction[3]; //!< Cartesian direction v, normalized at preparation.
        double mask[3];      //!< b0, b1, b2 of the directional absorption mask.
    };

    //! @brief A directional 3D reflection processor for ACN/SN3D sound fields.
    //! @details The processor consumes the interleaved (one frame of
    //! (order+1)^2 ACN/SN3D channels) output of an Encoder<Hoa3d, double>.
    //! Every degree l owns one positive integer delay d_l shared by all of its
    //! 2l+1 components. For each input frame x the processor first reads the
    //! delayed history z, emits it as the pure wet signal and writes the
    //! feedback state s = x + g A z exactly once, A being the projected
    //! reflection operator and g the feedback gain (0 <= g < 1).
    //!
    //! Parameter preparation (spherical integration, normalization, mask
    //! validation) only happens in submit(); process() never allocates, frees
    //! memory or integrates, and its memory footprint does not depend on the
    //! track length. Invalid submissions return false and leave the playing
    //! state untouched.
    class Reflection3d
    {
    public:

        //! @brief Constructor.
        //! @param order          The decomposition order, from 1 to 5.
        //! @param degree_delays  One positive delay per degree (order+1 values).
        //! @param feedback       The feedback gain g, with 0 <= g < 1.
        Reflection3d(size_t order, const size_t* degree_delays, double feedback);

        //! @brief Destructor.
        ~Reflection3d();

        //! @brief Prepares and submits a new reflection operator.
        //! @details The preparation owns its data and never touches the playing
        //! state before success. With transition_frames == 0 the operator is
        //! switched immediately; otherwise the next frames cross-fade from the
        //! old operator to the new one with weights j/F (j counted from 1).
        //! Submissions are rejected while a transition is running, and invalid
        //! parameters always return false without altering the state.
        //! @param params            The reflection parameters.
        //! @param transition_frames The transition length F in frames.
        //! @return true on success, false if the parameters are rejected or a
        //! transition is already running.
        bool submit(const ReflectionParameters& params, size_t transition_frames);

        //! @brief Processes interleaved frames and emits the pure wet signal.
        //! @details Input and output may alias. A zero-frame call does not
        //! advance anything and accepts null pointers.
        //! @param interleaved_input The input frames, channels interleaved.
        //! @param interleaved_wet   The wet output frames, channels interleaved.
        //! @param frames            The number of frames.
        void process(const double* interleaved_input,
                     double* interleaved_wet,
                     size_t frames);

        //! @brief Clears the delay histories.
        //! @details The final target reflection parameters are retained: a
        //! running transition is finalized to its target operator.
        void reset();

    private:

        size_t              m_order = 0;
        size_t              m_channels = 0;
        double              m_feedback = 0.;
        std::vector<size_t> m_delays {};        // one delay per degree
        std::vector<size_t> m_channel_degree {};
        std::vector<size_t> m_ring_offset {};   // first history slot of a channel
        std::vector<size_t> m_ring_position {}; // next write / oldest slot
        std::vector<double> m_history {};       // flat per-channel ring storage
        std::vector<double> m_op_current {};    // K*K, active operator
        std::vector<double> m_op_target {};     // K*K, prepared operator
        std::vector<double> m_op_blend {};      // K*K, per-frame cross-fade
        std::vector<double> m_input_frame {};   // K, survives in-place calls
        std::vector<double> m_delayed_frame {}; // K
        size_t              m_transition_total = 0;
        size_t              m_transition_position = 0;
    };
}

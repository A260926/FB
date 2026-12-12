/*
 * mbsolve: An open-source solver tool for the Maxwell-Bloch equations.
 *
 * Copyright (c) 2016, Computational Photonics Group, Technical University of
 * Munich.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software Foundation,
 * Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
 */

#ifndef MBSOLVE_COPY_LIST_ENTRY_H
#define MBSOLVE_COPY_LIST_ENTRY_H

#include <cmath>
#include <memory>
#include <mbsolve/lib/record.hpp>
#include <mbsolve/lib/result.hpp>
#include <mbsolve/lib/scenario.hpp>
#include <mbsolve/lib/types.hpp>

/* TODO: needs improvement */
#ifdef XEON_PHI_OFFLOAD
#define __mb_on_device __attribute__((target(mic)))
#else
#ifdef __CUDACC__
#define __mb_on_device __host__ __device__
#include <math.h>
#else
#define __mb_on_device
#endif
#endif

namespace mbsolve {

/**
 * This internal class is the device-side equivalent to \ref copy_list_entry.
 * It stores all data required to copy result data from the simulation
 * arrays into the corresponding \ref result object.
 * \ingroup MBSOLVE_LIB_INT
 */
class copy_list_entry_dev
{
    friend class copy_list_entry;

private:
    uint64_t m_rows;
    uint64_t m_cols;

    /* true if every time step is recorded, false for interval sampling */
    bool m_every_step;

    /* timestep size / sampling interval (only used if not m_every_step) */
    real m_dt_over_interval;

    uint64_t m_position_idx;

    record::type m_type;
    uint64_t m_col_idx;
    uint64_t m_row_idx;

    bool m_is_complex;

    /*
     * Floating-point floor with a small relative tolerance, so that a
     * value that is supposed to be an exact integer (e.g. the end time
     * divided by the sampling interval) is not rounded down by one due
     * to floating-point round-off.
     */
    __mb_on_device static uint64_t floor_tolerant(real x)
    {
        real eps = 1e-12 * (1.0 + (x > 0 ? x : -x));
        return (uint64_t) floor(x + eps);
    }

    /*TODO make members private -> friend/nested with copy_list_entry? */

public:
    /**
     * Returns the row index of the sample in which the state at time
     * step \p iteration is stored. For interval sampling, sample k is
     * taken at the first time step whose time is not earlier than
     * k times the sampling interval.
     */
    __mb_on_device uint64_t get_record_index(uint64_t iteration) const
    {
        if (m_every_step) {
            return iteration;
        }
        uint64_t idx =
            floor_tolerant((real) iteration * m_dt_over_interval);
        return (idx < m_rows) ? idx : m_rows - 1;
    }

    /**
     * Determines whether the state at time step \p iteration has to be
     * recorded. All decisions are derived from the (bounded) record
     * index, so there is no unsigned integer wrap-around and no
     * undefined behavior, including for iteration 0.
     */
    __mb_on_device bool hasto_record(uint64_t iteration) const
    {
        if (m_every_step) {
            return true;
        }
        if (iteration == 0) {
            return true;
        }
        return get_record_index(iteration) !=
            get_record_index(iteration - 1);
    }

    __mb_on_device bool is_complex() const { return m_is_complex; }

    __mb_on_device record::type get_type() const { return m_type; }

    __mb_on_device uint64_t get_col_idx() const { return m_col_idx; }

    __mb_on_device uint64_t get_row_idx() const { return m_row_idx; }

    __mb_on_device uint64_t get_position() const { return m_position_idx; }

    __mb_on_device uint64_t get_cols() const { return m_cols; }

    __mb_on_device uint64_t get_rows() const { return m_rows; }
};

/**
 * This internal class stores all data required to copy result data from
 * the simulation arrays to the \ref result class.
 * \ingroup MBSOLVE_LIB_INT
 */
class copy_list_entry
{
private:
    std::shared_ptr<result> m_result;
    std::shared_ptr<const record> m_record;

    /* m_dev members */

    copy_list_entry_dev m_dev;

public:
    copy_list_entry(
        std::shared_ptr<const record> rec,
        std::shared_ptr<const scenario> scen)
      : m_record(rec)
    {
        uint64_t num_timesteps = scen->get_num_timesteps();
        real timestep = scen->get_timestep_size();

        if (rec->get_interval() <= timestep) {
            /* record at every time step */
            m_dev.m_every_step = true;
            m_dev.m_dt_over_interval = 1.0;
            m_dev.m_rows = num_timesteps;
        } else {
            /*
             * Samples are located at times k * interval that do not
             * exceed the simulation end time. Count them inclusive of
             * both ends, so an end time that is an integer multiple of
             * the sampling interval yields a last sample exactly at the
             * end time.
             */
            m_dev.m_every_step = false;
            m_dev.m_dt_over_interval =
                timestep / rec->get_interval();
            m_dev.m_rows =
                copy_list_entry_dev::floor_tolerant(
                    scen->get_endtime() / rec->get_interval()) +
                1;
        }

        if (rec->get_position() < 0.0) {
            /* copy complete grid */
            m_dev.m_position_idx = 0;
            m_dev.m_cols = scen->get_num_gridpoints();
        } else {
            m_dev.m_position_idx =
                (uint64_t) std::round(
                    rec->get_position() / scen->get_gridpoint_size());
            m_dev.m_cols = 1;
        }

        /* create result */
        m_result = std::make_shared<result>(
            rec->get_name(), (unsigned int) m_dev.m_cols,
            (unsigned int) m_dev.m_rows);

        m_dev.m_type = rec->get_type();
        m_dev.m_is_complex = rec->is_complex();

        m_dev.m_col_idx = rec->get_col();
        m_dev.m_row_idx = rec->get_row();
    }

    const copy_list_entry_dev& get_dev() const { return m_dev; }

    record::type get_type() const { return m_dev.get_type(); }

    uint64_t get_col_idx() const { return m_dev.get_col_idx(); }

    uint64_t get_row_idx() const { return m_dev.get_row_idx(); }

    bool hasto_record(uint64_t iteration) const
    {
        return m_dev.hasto_record(iteration);
    }

    bool is_complex() const { return m_dev.m_is_complex; }

    uint64_t get_position() const { return m_dev.m_position_idx; }

    uint64_t get_cols() const { return m_dev.m_cols; }

    uint64_t get_rows() const { return m_dev.m_rows; }

    uint64_t get_size() const { return m_dev.m_cols * m_dev.m_rows; }

    std::shared_ptr<const record> get_record() const { return m_record; };

    std::shared_ptr<result> get_result() const { return m_result; }

    std::vector<real>::iterator get_result_real(
        uint64_t row,
        uint64_t gridpoint = 0) const
    {
        return m_result->get_data_real_it(
            (unsigned int) row, (unsigned int) gridpoint);
    }

    std::vector<real>::iterator get_result_imag(
        uint64_t row,
        uint64_t gridpoint = 0) const
    {
        return m_result->get_data_imag_it(
            (unsigned int) row, (unsigned int) gridpoint);
    }
};
}

#endif

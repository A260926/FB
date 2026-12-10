//base_marcher.cpp

// this file is a C++ implementation of the fast marching method. The
// code in this file is independent of Python.

#include "base_marcher.h"
#include "fmheap.h"
#include "math.h"
#include <vector>

baseMarcher::baseMarcher(const DoubleField &phi, const DoubleField &speed,
                         const MaskField &mask, const MaskField &extMask,
                         double *dx, double *distance, double *f_ext,
                         int ndim, const int *shape,
                         bool self_test, int order, double narrow,
                         int periodic)
  : narrow_(narrow),
    order_(order),
    heap_(nullptr),
    periodic_(periodic),
    self_test_(self_test),
    state_(nullptr),
    heapStorage_(nullptr),
    maxHeap_(0),
    distance_(distance),
    f_ext_(f_ext),
    phi_(phi),
    speed_(speed),
    mask_(mask),
    extMask_(extMask),
    dx_(dx),
    error_(1),
    dim_(ndim),
    size_(1)
{
  for (int i = 0; i < dim_; i++)
  {
    shape_[i] = shape[i];
    size_    *= shape[i];
    idx2_[i]  = 1 / dx_[i] / dx_[i];
  }
  for (int i = 0; i < dim_; i++)
  {
    int prod = 1;
    for (int j = i + 1; j < dim_; j++) prod *= shape_[j];
    shift_[i] = prod;
  }
}

baseMarcher::~baseMarcher()
{
}

void baseMarcher::buildState()
{
  for (int i = 0; i < size_; i++)
    state_[i] = mask_.get(i) ? ST_MASK : ST_FAR;
}

void baseMarcher::march()
{
  // Per-cell state and the narrow-band address heap are two int buffers
  // whose combined size is bounded tightly. The state buffer holds one
  // entry per cell; the heap only ever holds the far cells that have
  // entered the narrow band, so it is sized to the far-field count
  // (maxHeap), measured after the frozen cells are initialised. Every
  // valid run freezes at least one cell, hence maxHeap < size_ and the
  // combined storage stays strictly under two result-array sizes.
  std::vector<int> stateBlock(static_cast<std::size_t>(size_));
  state_ = stateBlock.data();

  buildState();
  prepareState();
  initializeFrozen();

  int maxHeap = 0;
  for (int i = 0; i < size_; i++)
    if (state_[i] == ST_FAR) maxHeap++;

  std::vector<int> heapBlock(static_cast<std::size_t>(maxHeap > 0 ? maxHeap : 1));
  heapStorage_ = heapBlock.data();
  maxHeap_ = maxHeap;

  heap_ = std::make_unique<fmheap>(distance_, state_, heapStorage_,
                                   maxHeap, self_test_);
  initalizeNarrow();
  solve();
  cleanUp();
}

void baseMarcher::initalizeNarrow()
{
  // for each point in the far field check if neighbor is frozen
  // if so calculate distance and insert into heap
  for (int i = 0; i < size_; i++)
  {
    if (state_[i] == ST_FAR)
    {
      for (int dim = 0; dim < dim_; dim++)
      {
        for (int j = -1; j < 2; j += 2) // each direction
        {
          int naddr = _getN(i, dim, j, ST_MASK);
          if (naddr != -1 && state_[naddr] == ST_FROZEN)
          if (state_[i] == ST_FAR)
          {
            double d;
            if (order_ == 2)
              d = updatePointOrderTwo(i);
            else
              d = updatePointOrderOne(i);

            distance_[i] = d;
            heap_->push(i);
          }
        } // for each direction
      } // for each dimension
    } // each far field point
  }
}

// now we apply the fast marching algorithm main loop
// (1) take the smallest narrow band element and
//     freeze it.
// (2) for each neighbor of the frozen point calculate distance based
// on frozen elements
//     - mark each neighbor as narrow band and stick it
//       into the heap
//     - if the neighbor is already in the heap update the
//       distance value.
void baseMarcher::solve()
{
  int frozenCount = 0;
  for (int i = 0; i < size_; i++)
    if (state_[i] == ST_FROZEN) frozenCount++;
  if (!frozenCount)
  {
    error_ = 2;
    return;
  }

  // The equal-value freeze batch is stored in the tail slots of the heap
  // block rather than in a separately allocated buffer. After B pops the
  // live heap only occupies [0, maxHeap_-B), and pushes during the update
  // phase never grow past that point (each frozen cell permanently frees
  // one of the maxHeap_ entries), so the batch slots never overlap the
  // live heap. This keeps a planar front -- which freezes a whole layer at
  // once -- from needing an extra layer-sized allocation.
  while (!heap_->empty())
  {
    double value = 0;
    int    addr = 0;
    heap_->pop(&addr);
    value = fabs(distance_[addr]);

    if ((narrow_ != 0) && (fabs(value) > narrow_))
    {
      break;
    }
    state_[addr] = ST_FROZEN;
    finalizePoint(addr, value);
    int batch = 0;
    heapStorage_[maxHeap_ - 1 - batch] = addr;
    batch++;

    bool done = false;
    while (!done)
    {
      if (!heap_->empty() && value == heap_->peek())
      {
        double l_value = 0;
        int    l_addr = 0;
        heap_->pop(&l_addr);
        l_value = fabs(distance_[l_addr]);
        state_[l_addr] = ST_FROZEN;
        finalizePoint(l_addr, l_value);
        heapStorage_[maxHeap_ - 1 - batch] = l_addr;
        batch++;
      }
      else
        done = true;
    }

    for (int b = 0; b < batch; b++)
    {
      int faddr = heapStorage_[maxHeap_ - 1 - b];

      for (int dim = 0; dim < dim_; dim++)
      {
        for (int j = -1; j < 2; j += 2) // each direction
        {
          int naddr = _getN(faddr, dim, j, ST_FROZEN);
          if (naddr != -1 && state_[naddr] != ST_FROZEN)
          {
            if (state_[naddr] >= 0) // in the narrow band / heap
            {
              double d;
              if (order_ == 2)
                d = updatePointOrderTwo(naddr);
              else
                d = updatePointOrderOne(naddr);
              if (d)
              {
                heap_->set(naddr, d);
              }
            }
            else if (state_[naddr] == ST_FAR)
            {
              double d;
              if (order_ == 2)
                d = updatePointOrderTwo(naddr);
              else
                d = updatePointOrderOne(naddr);
              if (d)
              {
                distance_[naddr] = d;
                heap_->push(naddr);
              }
            }
          }
          //==========================================================
          // update the far point in the second order stencil
          // "jump" over a Frozen point if needed
          if (order_ == 2)
          {
            int local_naddr = _getN(faddr, dim, j, ST_MASK);
            if (local_naddr != -1 && state_[local_naddr] == ST_FROZEN)
            {
              int naddr2 = _getN(faddr, dim, j * 2, ST_FROZEN);
              if (naddr2 != -1 && state_[naddr2] >= 0)
              {
                double d = updatePointOrderTwo(naddr2);
                if (d)
                {
                  heap_->set(naddr2, d);
                }
              }
            }
          }
          //==========================================================
        } // for each direction
      } // for each dimension
    }
  } // main loop of Fast Marching Method

  // add back mask here. The python wrapper will look for elements
  // equal to maxDouble and add the mask back
  for (int i = 0; i < size_; i++)
  {
    if (state_[i] != ST_FROZEN) distance_[i] = maxDouble;
  }
  error_ = 0;
  return;
}

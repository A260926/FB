//fmheap.cpp

// Compact counterpart of heap.cpp. See fmheap.h for the memory layout.
// The sift bookkeeping is a direct translation of the original heap so
// that ties (equal keys) are broken in exactly the same order.

#include "fmheap.h"
#include <cmath>
#include <cstdlib>
#include <stdexcept>

fmheap::fmheap(double *distance, int *state, int *heapBuffer, int capacity,
               bool selfTest)
  : capacity_(capacity),
    heapLength_(0),
    heap_(heapBuffer),
    state_(state),
    distance_(distance),
    selfTest_(selfTest)
{
}

fmheap::~fmheap()
{
  // heap_ is caller-owned; nothing to free here
}

double fmheap::key(int address) const
{
  return fabs(distance_[address]);
}

void fmheap::push(int address)
{
  if (heapLength_ == capacity_)
    throw std::runtime_error("heap push error: heap full\n");
  int pos = heapLength_;
  heap_[pos] = address;
  state_[address] = pos;
  ++heapLength_;
  siftToRoot(pos);
  if (selfTest_) test();
}

void fmheap::pop(int *address)
{
  if (heapLength_ == 0)
    throw std::runtime_error("heap pop error: empty heap\n");
  *address = heap_[0];
  int last = heap_[heapLength_ - 1];
  heap_[0] = last;
  state_[last] = 0;
  --heapLength_;
  siftToLeaves(0);
  if (selfTest_) test();
}

double fmheap::peek() const
{
  if (heapLength_ == 0)
    throw std::runtime_error("heap peek error: empty heap\n");
  return key(heap_[0]);
}

void fmheap::set(int address, double newDistance)
{
  double oldDistance = key(address);
  int pos = state_[address];
  distance_[address] = newDistance;
  double newKey = fabs(newDistance);
  if (newKey > oldDistance)
  {
    siftToLeaves(pos);
  }
  if (key(heap_[pos]) != newKey)
  {
    if (selfTest_) test();
    return;
  }
  siftToRoot(pos);
  if (selfTest_) test();
}

// move the item at pos toward the root (orig _siftDown)
void fmheap::siftToRoot(int pos)
{
  int item = heap_[pos];
  while (pos > 0)
  {
    int parentPos = (pos - 1) >> 1;
    int parent = heap_[parentPos];
    if (key(item) < key(parent))
    {
      heap_[pos] = parent;
      state_[parent] = pos;
      pos = parentPos;
      continue;
    }
    break;
  }
  heap_[pos] = item;
  state_[item] = pos;
}

// move the item at startPos toward the leaves, then restore the heap
// invariant back up to startPos (orig _siftUp)
void fmheap::siftToLeaves(int startPos)
{
  int endPos = heapLength_;
  int item = heap_[startPos];
  int pos = startPos;
  int childPos = 2 * pos + 1;
  while (childPos < endPos)
  {
    int rightPos = childPos + 1;
    if ((rightPos < endPos) &&
        !(key(heap_[childPos]) < key(heap_[rightPos])))
    {
      childPos = rightPos;
    }
    int child = heap_[childPos];
    heap_[pos] = child;
    state_[child] = pos;
    pos = childPos;
    childPos = 2 * pos + 1;
  }
  heap_[pos] = item;
  state_[item] = pos;

  while (pos > startPos)
  {
    int parentPos = (pos - 1) >> 1;
    int parent = heap_[parentPos];
    if (key(item) < key(parent))
    {
      heap_[pos] = parent;
      state_[parent] = pos;
      pos = parentPos;
      continue;
    }
    break;
  }
  heap_[pos] = item;
  state_[item] = pos;
}

void fmheap::test() const
{
  for (int i = 0; i < heapLength_; ++i)
  {
    int c[2];
    c[0] = 2 * i + 1;
    c[1] = c[0] + 1;
    for (int j = 0; j < 2; ++j)
    {
      if (c[j] < heapLength_)
      {
        double dp = key(heap_[i]);
        double dc = key(heap_[c[j]]);
        if (!(dp <= dc))
        {
          throw std::runtime_error("heap invariant violation");
        }
      }
    }
  }
  for (int i = 0; i < heapLength_; ++i)
  {
    if (state_[heap_[i]] != i)
    {
      throw std::runtime_error("heap backpointer inconsistancy");
    }
  }
}

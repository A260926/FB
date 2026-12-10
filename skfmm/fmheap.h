// fmheap.h
//
// Compact indexed binary min heap used by the fast marching marchers.
//
// The original heap (see heap.h) keeps four N-sized arrays: a parallel
// distance array, a heap ordering array, an address list and a back
// pointer list. The marcher additionally keeps a forward pointer array.
//
// This version stores only the grid addresses in heap order. The heap
// key is read directly from the marcher distance array, so no parallel
// copy of the values is kept. A single state array owned by the marcher
// maps each grid address to its current heap slot (the forward and back
// pointers collapse into one). Non-negative state values are heap slots;
// the marcher uses negative sentinels for far, frozen and masked cells.
//
// The sift operations use the same strict less-than comparison as the
// original heap, so equal keys keep their relative ordering and the
// resulting freeze sequence is unchanged.
#pragma once

class fmheap
{
 public:
  // distance is the marcher output array; heap keys are fabs(distance[a]).
  // state maps grid addresses to heap slots / marcher sentinels.
  // heapBuffer is caller-owned storage with room for capacity addresses
  // (the marcher allocates it together with the state array in one
  // block). capacity is the maximum number of addresses that may be
  // pushed, i.e. the number of far-field cells.
  fmheap(double *distance, int *state, int *heapBuffer, int capacity,
         bool selfTest = false);
  ~fmheap();

  // Add a grid address whose distance (key) is already stored in the
  // marcher distance array. The caller must hold state[addr] as a
  // far/frozen sentinel; it is replaced by the heap slot.
  void push(int address);

  // Remove the smallest address. The caller is responsible for marking
  // the returned address frozen in the state array.
  void pop(int *address);

  // Write the (signed) new distance of an address already in the heap and
  // restore the heap ordering, mirroring heap::set in heap.cpp.
  void set(int address, double newDistance);

  bool empty() const { return heapLength_ == 0; }

  // Key of the top element, fabs(distance[addr]).
  double peek() const;

 private:
  void test() const;
  inline double key(int address) const;
  inline void siftToRoot(int pos);   // orig _siftDown
  inline void siftToLeaves(int pos); // orig _siftUp

  int      capacity_;
  int      heapLength_;
  int    * heap_;     // heap slot -> grid address (caller-owned buffer)
  int    * state_;    // grid address -> heap slot / marcher sentinel
  double * distance_; // marcher output, provides the keys
  bool     selfTest_;
};

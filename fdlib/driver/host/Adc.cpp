#include "Adc.h"
//@% for inst in Adc.instances
//@% set prefix = "FdAdc_" ~ inst.name ~ "_"

static float /*@ prefix -@*/ samples[/*@ prefix -@*/ Count];
FdAdcHandle /*@ inst.name @*/ = {false, false, 0, /*@ prefix -@*/ samples};
static uint16_t /*@ prefix -@*/ inputs[/*@ prefix -@*/ Count];
static uint16_t /*@ prefix -@*/ snapshot[/*@ prefix -@*/ Count];

static void /*@ prefix -@*/ Start(FdAdcHandle* h) {
  if (!h->index) {
    for (unsigned i = 0; i < /*@ prefix -@*/ Count; ++i) /*@ prefix -@*/ snapshot[i] = /*@ prefix -@*/ inputs[i];
  }
}

static bool /*@ prefix -@*/ Poll(FdAdcHandle* h, uint16_t* code) {
  *code = /*@ prefix -@*/ snapshot[h->index];
  return true;
}

//@% include "Gen/Adc.j2"
bool /*@ prefix -@*/ Input(FdAdcHandle* h, unsigned rank, uint16_t code) {
  if (h != &/*@ inst.name @*/ || rank >= /*@ prefix -@*/ Count || code > 4095) return false;
  /*@ prefix -@*/ inputs[rank] = code;
  return true;
}
//@% endfor

/*
 * Open Chinese Convert
 *
 * Copyright 2010-2026 Carbo Kuo and contributors
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <cstring>

#include "ConversionChain.hpp"
#include "Converter.hpp"
#include "FastConverter.hpp"
#include "Segments.hpp"

using namespace opencc;

Converter::Converter(const std::string& _name, SegmentationPtr _segmentation,
                     ConversionChainPtr _conversionChain)
    : name(_name), segmentation(_segmentation),
      conversionChain(_conversionChain),
      fastPath(std::make_shared<FastConverter>(_segmentation,
                                                _conversionChain)) {}

Converter::~Converter() = default;

std::string Converter::Convert(const std::string& text) const {
  if (fastPath->IsAvailable()) {
    return fastPath->Convert(text);
  }
  const SegmentsPtr& segments = segmentation->Segment(text);
  const SegmentsPtr& converted = conversionChain->Convert(segments);
  return converted->ToString();
}

size_t Converter::Convert(const char* input, char* output) const {
  const std::string& converted = Convert(input);
  strcpy(output, converted.c_str());
  return converted.length();
}

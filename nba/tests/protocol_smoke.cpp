// Compile-time and link-time smoke test for the portable protocol headers.
//
// This does not test behaviour yet; it makes sure the headers build with a
// non-MSVC compiler and without any Windows headers.

#include <cstdint>
#include <type_traits>

#include "CANDefines.h"
#include "CCompuMethod.h"
#include "CommonDefines.h"
#include "FlexRayDefines.h"
#include "FlexRayEnums.h"
#include "ICluster.h"
#include "IClusterProps.h"
#include "LINDefines.h"
#include "ProtocolsDefinitions.h"

static_assert(std::is_same<UID_ELEMENT, std::uint64_t>::value,
              "UID_ELEMENT must be 64 bit");
static_assert(sizeof(UID_ELEMENT) == 8, "UID_ELEMENT must be 8 bytes");

int main() {
  ETYPE_BUS bus = CAN;
  const std::uint64_t id = 0;
  ICluster* cluster = nullptr;
  IElement* element = nullptr;

  // Keep the pointers used so the compiler does not warn about unused values.
  (void)cluster;
  (void)element;
  (void)id;

  return bus == CAN ? 0 : 1;
}

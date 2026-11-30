#pragma once

#include <stdexcept>

namespace storm
{
// The game's program could not be started by this build (its scripts do not compile under the running profile's
// rules: an unsupported or damaged game). The host shows it to the player as such, not as an engine fault.
class GameStartError : public std::runtime_error
{
  public:
    using std::runtime_error::runtime_error;
};
} // namespace storm

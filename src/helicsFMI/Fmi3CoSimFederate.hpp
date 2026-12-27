/*
Copyright (c) 2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC. See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#pragma once

#include "fmi/fmi_import/fmi3CoSimulation.h"
#include "fmi/fmi_import/fmiUnits.h"
#include "helics/application_api/Inputs.hpp"
#include "helics/application_api/Publications.hpp"
#include "helics/application_api/ValueFederate.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace helicsfmi {
class Fmi3CoSimFederate {
  public:
    Fmi3CoSimFederate(std::string_view name,
                      std::unique_ptr<fmi3::CoSimulation> fmu,
                      const helics::FederateInfo& info);
    void configure(helics::Time step,
                   const std::vector<std::string>& selectedInputs = {},
                   const std::vector<std::string>& selectedOutputs = {});
    void set(const std::string& name, const std::string& value);
    bool setFlag(const std::string& name, bool value);
    bool run(helics::Time stop);
    helics::ValueFederate* operator->() { return &fed; }

  private:
    struct InputBinding {
        const fmi3::Variable* variable;
        helics::Input input;
    };
    struct OutputBinding {
        const fmi3::Variable* variable;
        helics::Publication publication;
    };
    void publishOutputs();
    void readInputs();
    helics::ValueFederate fed;
    std::unique_ptr<fmi3::CoSimulation> instance;
    std::vector<InputBinding> inputs;
    std::vector<OutputBinding> outputs;
    FmiUnitMapping timeUnits;
    helics::Time stepTime{1.0};
    bool configured{false};
};
}  // namespace helicsfmi

/*
Copyright (c) 2017-2026,
Battelle Memorial Institute; Lawrence Livermore National Security, LLC; Alliance
for Sustainable Energy, LLC.  See the top-level NOTICE for additional details.
All rights reserved. SPDX-License-Identifier: BSD-3-Clause
*/
#pragma once

#include "FmiHelics.hpp"
#include "FmiHelicsLogging.hpp"
#include "fmi/fmi_import/fmi3ModelExchange.h"
#include "fmi/fmi_import/fmiImport.h"
#include "fmi/fmi_import/fmiObjects.h"
#include "fmi/fmi_import/fmiUnits.h"
#include "helics/application_api/Inputs.hpp"
#include "helics/application_api/Publications.hpp"
#include "helics/application_api/ValueFederate.hpp"
#include "solvers/SolvableObject.hpp"

#include <format>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace griddyn {
class SolverMode;
}  // namespace griddyn

namespace helicsfmi {
/** class defining a modelExchange federate*/
class FmiModelExchangeFederate: public griddyn::SolvableObject {
  public:
    FmiModelExchangeFederate(const std::string& name,
                             const std::string& fmu,
                             const helics::FederateInfo& fedInfo);
    FmiModelExchangeFederate(const std::string& name,
                             std::shared_ptr<fmi2ModelExchangeObject> obj,
                             const helics::FederateInfo& fedInfo);
    FmiModelExchangeFederate(const std::string& name,
                             std::unique_ptr<fmi3::ModelExchange> obj,
                             const helics::FederateInfo& fedInfo);
    FmiModelExchangeFederate(const std::string& name,
                             helics::CoreApp& core,
                             const std::string& fmu,
                             const helics::FederateInfo& fedInfo);
    FmiModelExchangeFederate(const std::string& name,
                             std::shared_ptr<fmi2ModelExchangeObject> obj,
                             helics::CoreApp& core,
                             const helics::FederateInfo& fedInfo);

    virtual ~FmiModelExchangeFederate();
    /** configure the federate using the specified inputs and outputs*/
    void configure(helics::Time step, helics::Time start = helics::timeZero);
    /** set a string list of inputs*/
    void setInputs(std::vector<std::string> input_names);
    /** set a string list of outputs*/
    void setOutputs(std::vector<std::string> output_names);
    /** set a list of connections*/
    void setConnections(std::vector<std::string> conn);
    /** add an input*/
    void addInput(const std::string& input_name);
    /** add an output*/
    void addOutput(const std::string& output_name);
    /** add a connection*/
    void addConnection(const std::string& conn);
    /** Run model exchange to the requested stop time. */
    bool run(helics::Time stop);

    /** get the underlying HELICS federate*/
    helics::ValueFederate* operator->() { return &fed; }

    void logMessage(int logLevel, std::string_view message);

    /** set a parameter*/
    template<typename... Args>
    void set(Args&&... args)
    {
        if (me) {
            me->set(std::forward<Args>(args)...);
        } else if constexpr (requires { setFmi3(std::forward<Args>(args)...); }) {
            setFmi3(std::forward<Args>(args)...);
        } else {
            throw std::invalid_argument("FMI 3 model exchange parameters require a variable name");
        }
    }

    /** set flags on the object or federate*/
    bool setFlag(const std::string& flag, bool val);

    virtual solver_index_type jacobianSize(const griddyn::SolverMode& sMode) const override;

    virtual void guessCurrentValue(double time,
                                   double state[],
                                   double dstate_dt[],
                                   const griddyn::SolverMode& sMode) override;

    virtual int residualFunction(double time,
                                 const double state[],
                                 const double dstate_dt[],
                                 double resid[],
                                 const griddyn::SolverMode& sMode) noexcept override;

    virtual int derivativeFunction(double time,
                                   const double state[],
                                   double dstate_dt[],
                                   const griddyn::SolverMode& sMode) noexcept override;

    virtual int algUpdateFunction(double time,
                                  const double state[],
                                  double update[],
                                  const griddyn::SolverMode& sMode,
                                  double alpha) noexcept override;

    virtual int jacobianFunction(double time,
                                 const double state[],
                                 const double dstate_dt[],
                                 MatrixData<double>& matrix,
                                 double jacConst,
                                 const griddyn::SolverMode& sMode) noexcept override;
    virtual int rootFindingFunction(double time,
                                    const double state[],
                                    const double dstate_dt[],
                                    double roots[],
                                    const griddyn::SolverMode& sMode) noexcept override;

    virtual int dynAlgebraicSolve(double time,
                                  const double diffState[],
                                  const double deriv[],
                                  const griddyn::SolverMode& sMode) noexcept override;

  private:
    void loadModel(const std::string& fmu, const std::string& name);
    void loadFMUInformation();
    void setFmi3(const std::string& name, const std::string& value);
    template<typename T>
        requires std::is_arithmetic_v<std::remove_cvref_t<T>>
    void setFmi3(const std::string& name, T&& value)
    {
        setFmi3(name, std::format("{}", value));
    }
    void publishOutputs();
    void readInputs();
    bool inputsUpdated() const;
    bool runSimulation(helics::Time stop);
    void terminateModel();
    void setPoint(double time, std::span<const double> states);
    void getStates(std::span<double> states);
    void getDerivatives(std::span<double> values);
    void getEventIndicators(std::span<double> values);

    helics::ValueFederate fed;  //!< the federate
    std::shared_ptr<fmi2ModelExchangeObject> me;  //!< the model exchange object
    std::unique_ptr<fmi3::ModelExchange> me3;
    std::vector<const fmi3::Variable*> inputs3;
    std::vector<const fmi3::Variable*> outputs3;

    std::vector<std::string> input_list;
    std::vector<std::string> output_list;
    std::vector<std::string> connections;
    helics::Time stepTime{helics::timeEpsilon};  //!< the step time for the Federate
    helics::Time timeBias{
        helics::timeZero};  //!< the starting time for the FMU with a bias shift from 0
    std::vector<helics::Publication> pubs;  //!< known publications
    std::vector<helics::Input> inputs;  //!< known subscriptions
    std::vector<FmiUnitMapping> inputUnits;
    std::vector<FmiUnitMapping> outputUnits;
    FmiUnitMapping timeUnits;
    bool configured{false};
    int logLevel{HELICS_LOG_LEVEL_SUMMARY};
};

}  // namespace helicsfmi

/*
 * LLNS Copyright Start
 * Copyright (c) 2014-2018, Lawrence Livermore National Security
 * This work was performed under the auspices of the U.S. Department
 * of Energy by Lawrence Livermore National Laboratory in part under
 * Contract W-7405-Eng-48 and in part under Contract DE-AC52-07NA27344.
 * Produced at the Lawrence Livermore National Laboratory.
 * All rights reserved.
 * For details, see the LICENSE file.
 * LLNS Copyright End
 */

#include "arkodeInterface.h"

#include "gmlc/utilities/stringOps.h"
#include "gmlc/utilities/vectorOps.hpp"

#include <arkode/arkode.h>
#include <arkode/arkode_arkstep.h>

#ifdef KLU_ENABLE
#    include <sunlinsol/sunlinsol_klu.h>
#endif

#include <cassert>
#include <format>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <sunlinsol/sunlinsol_dense.h>
#include <vector>

namespace griddyn {
namespace solvers {
    int arkodeFunc(sunrealtype time, N_Vector state, N_Vector dstate_dt, void* user_data);
    int arkodeJac(sunrealtype time,
                  N_Vector state,
                  N_Vector dstate_dt,
                  SUNMatrix J,
                  void* user_data,
                  N_Vector tmp1,
                  N_Vector tmp2,
                  N_Vector tmp3);

    int arkodeRootFunc(sunrealtype time, N_Vector state, sunrealtype* gout, void* user_data);

    arkodeInterface::arkodeInterface(const std::string& objName): sundialsInterface(objName)
    {
        mode.dynamic = true;
        mode.differential = true;
        mode.algebraic = false;
    }

    arkodeInterface::arkodeInterface(SolvableObject* solveObj, const SolverMode& sMode):
        sundialsInterface(solveObj, sMode)
    {
        mode.dynamic = true;
        mode.differential = true;
        mode.algebraic = false;
    }

    arkodeInterface::~arkodeInterface()
    {
        if (solverMem != nullptr) {
            ARKodeFree(&solverMem);
        }
    }

    std::unique_ptr<SolverInterface> arkodeInterface::clone(bool fullCopy) const
    {
        std::unique_ptr<SolverInterface> si = std::make_unique<arkodeInterface>();
        arkodeInterface::cloneTo(si.get(), fullCopy);
        return si;
    }

    void arkodeInterface::cloneTo(SolverInterface* si, bool fullCopy) const
    {
        auto ai = dynamic_cast<arkodeInterface*>(si);
        if (ai != nullptr) {
            ai->maxStep = maxStep;
            ai->minStep = minStep;
            ai->step = step;
            ai->initialStepSpecified = initialStepSpecified;
            ai->explicitTable = explicitTable;
            ai->useCompensatedSums = useCompensatedSums;
        }
        sundialsInterface::cloneTo(si, fullCopy);
    }

    void arkodeInterface::allocate(count_t stateCount, count_t numRoots)
    {
        // load the vectors
        if (stateCount == svsize) {
            if (numRoots != rootCount) {
                if (flags[initialized_flag]) {
                    setRootFinding(numRoots);
                } else {
                    rootCount = numRoots;
                    rootsfound.resize(numRoots);
                }
            }
            return;
        }
        flags.reset(initialized_flag);

        a1.setRowLimit(stateCount);
        a1.setColLimit(stateCount);

        // update the rootCount
        rootCount = numRoots;
        rootsfound.resize(numRoots);

        // allocate the solverMemory
        if (solverMem != nullptr) {
            ARKodeFree(&(solverMem));
        }

        sundialsInterface::allocate(stateCount, numRoots);
        solverMem = ARKStepCreate(arkodeFunc, nullptr, ZERO, state, ctx);
        check_flag(solverMem, "ARKStepCreate", 0);
        applyArkodeOptions();
    }

    void arkodeInterface::applyArkodeOptions()
    {
        int retval = ARKStepSetTableNum(solverMem, ARKODE_DIRK_NONE, explicitTable);
        check_flag(&retval, "ARKStepSetTableNum", 1);
        retval = ARKodeSetUseCompensatedSums(solverMem, useCompensatedSums ? SUNTRUE : SUNFALSE);
        check_flag(&retval, "ARKodeSetUseCompensatedSums", 1);
    }

    void arkodeInterface::setMaxNonZeros(count_t nonZeroCount)
    {
        sundialsInterface::setMaxNonZeros(nonZeroCount);
        a1.reserve(nonZeroCount);
        a1.clear();
    }

    void arkodeInterface::set(const std::string& param, const std::string& val)
    {
        if (param == "arkodetable" || param == "erktable") {
            const auto tableName = gmlc::utilities::convertToLowerCase(val);
            if (tableName == "default" || tableName == "sofroniou" ||
                tableName == "sofroniou_spaletta" || tableName == "sofroniou-spaletta") {
                explicitTable = ARKODE_SOFRONIOU_SPALETTA_5_3_4;
            } else if (tableName == "ark436l2sa" || tableName == "ark436l2sa_erk_6_3_4") {
                explicitTable = ARKODE_ARK436L2SA_ERK_6_3_4;
            } else if (tableName == "ark437l2sa" || tableName == "ark437l2sa_erk_7_3_4") {
                explicitTable = ARKODE_ARK437L2SA_ERK_7_3_4;
            } else if (tableName == "ark324l2sa" || tableName == "ark324l2sa_erk_4_2_3") {
                explicitTable = ARKODE_ARK324L2SA_ERK_4_2_3;
            } else if (tableName == "ssp4" || tableName == "ssp_erk_4_2_3") {
                explicitTable = ARKODE_SSP_ERK_4_2_3;
            } else if (tableName == "ssp10" || tableName == "ssp_erk_10_3_4") {
                explicitTable = ARKODE_SSP_ERK_10_3_4;
            } else if (tableName == "ark548l2sa" || tableName == "ark548l2sa_erk_8_4_5") {
                explicitTable = ARKODE_ARK548L2SA_ERK_8_4_5;
            } else if (tableName == "ark548l2sab" || tableName == "ark548l2sa_b" ||
                       tableName == "ark548l2sab_erk_8_4_5") {
                explicitTable = ARKODE_ARK548L2SAb_ERK_8_4_5;
            } else if (tableName == "cashkarp" || tableName == "cash_karp") {
                explicitTable = ARKODE_CASH_KARP_6_4_5;
            } else if (tableName == "dormandprince" || tableName == "dormand_prince") {
                explicitTable = ARKODE_DORMAND_PRINCE_7_4_5;
            } else if (tableName == "fehlberg" || tableName == "fehlberg_6_4_5") {
                explicitTable = ARKODE_FEHLBERG_6_4_5;
            } else {
                throw invalidParameterValue(val);
            }
        } else if (param == "arkodecompensatedsums" || param == "compensatedsums") {
            const auto sumsMode = gmlc::utilities::convertToLowerCase(val);
            if (sumsMode == "on" || sumsMode == "true" || sumsMode == "yes") {
                useCompensatedSums = true;
            } else if (sumsMode == "off" || sumsMode == "false" || sumsMode == "no") {
                useCompensatedSums = false;
            } else {
                throw invalidParameterValue(val);
            }
        } else if (!param.empty()) {
            sundialsInterface::set(param, val);
            return;
        }
        if (solverMem != nullptr && !flags[initialized_flag]) {
            applyArkodeOptions();
        }
    }

    void arkodeInterface::set(const std::string& param, double val)
    {
        if (param == "maxiterations") {
            SolverInterface::set(param, val);
            if (flags[initialized_flag]) {
                int retval = ARKodeSetMaxNumSteps(solverMem, max_iterations);
                check_flag(&retval, "ARKodeSetMaxNumSteps", 1);
            }
            return;
        }
        bool checkStepUpdate = false;
        if (param == "step") {
            if ((maxStep < 0) || (maxStep == step)) {
                maxStep = val;
            }
            if (!initialStepSpecified) {
                step = (maxStep > 0.0) ? 0.5 * maxStep : val;
            }
            checkStepUpdate = true;
        } else if (param == "initialstep" || param == "initstep") {
            step = val;
            initialStepSpecified = true;
            checkStepUpdate = true;
        } else if (param == "maxstep") {
            maxStep = val;
            if (!initialStepSpecified && maxStep > 0.0) {
                step = 0.5 * maxStep;
            }
            checkStepUpdate = true;
        } else if (param == "minstep") {
            minStep = val;
            checkStepUpdate = true;
        } else {
            SolverInterface::set(param, val);
        }
        if (checkStepUpdate) {
            if (flags[initialized_flag]) {
                if (maxStep >= 0.0) {
                    ARKodeSetMaxStep(solverMem, maxStep);
                }
                if (minStep >= 0.0) {
                    ARKodeSetMinStep(solverMem, minStep);
                }
                if (step > 0.0) {
                    ARKodeSetInitStep(solverMem, step);
                }
            }
        }
    }

    double arkodeInterface::get(const std::string& param) const
    {
        long int val = -1;
        if ((param == "resevals") || (param == "iterationcount")) {
            if (flags[initialized_flag]) {
                ARKodeGetNumRhsEvals(solverMem, 0, &val);
            }
        } else if (param == "iccount") {
            val = icCount;
        } else if (param == "jac calls") {
            val = jacCallCount;
        } else {
            return sundialsInterface::get(param);
        }

        return static_cast<double>(val);
    }

    // output solver stats
    void arkodeInterface::logSolverStats([[maybe_unused]] solver_print_level logLevel,
                                         bool /*iconly*/) const
    {
        if (!flags[initialized_flag]) {
            return;
        }
        long int nst, nre, nfi, netf, nge;
        sunrealtype tolsfac, hlast, hcur;

        int retval = ARKodeGetNumRhsEvals(solverMem, 0, &nre);
        check_flag(&retval, "ARKodeGetNumExplicitRhsEvals", 1);
        retval = ARKodeGetNumRhsEvals(solverMem, 1, &nfi);
        check_flag(&retval, "ARKodeGetNumImplicitRhsEvals", 1);

        retval = ARKodeGetNumSteps(solverMem, &nst);
        check_flag(&retval, "ARKodeGetNumSteps", 1);
        retval = ARKodeGetNumErrTestFails(solverMem, &netf);
        check_flag(&retval, "ARKodeGetNumErrTestFails", 1);

        retval = ARKodeGetNumGEvals(solverMem, &nge);
        check_flag(&retval, "ARKodeGetNumGEvals", 1);
        ARKodeGetCurrentStep(solverMem, &hcur);

        ARKodeGetLastStep(solverMem, &hlast);
        ARKodeGetTolScaleFactor(solverMem, &tolsfac);

        const auto logstr = std::format("Arkode Run Statistics: \n"
                                        "Number of steps                    = {}\n"
                                        "Number of rhs evaluations (explicit/implicit) = {}/{}\n"
                                        "Number of error test failures      = {}\n"
                                        "Number of root fn. evaluations     = {}\n"
                                        "Current step                       = {:f}\n"
                                        "Last step                          = {:f}\n"
                                        "Tolerance scale factor             = {:f}\n",
                                        nst,
                                        nre,
                                        nfi,
                                        netf,
                                        nge,
                                        hcur,
                                        hlast,
                                        tolsfac);

        if (sobj != nullptr) {
            // sobj->log (sobj, logLevel, logstr);
        } else {
            std::cout << '\n' << logstr;
        }
    }

    void arkodeInterface::logErrorWeights([[maybe_unused]] solver_print_level logLevel) const
    {
        N_Vector eweight = NVECTOR_NEW(use_omp, svsize, ctx);
        N_Vector ele = NVECTOR_NEW(use_omp, svsize, ctx);

        sunrealtype* eldata = NVECTOR_DATA(use_omp, ele);
        sunrealtype* ewdata = NVECTOR_DATA(use_omp, eweight);
        int retval = ARKodeGetErrWeights(solverMem, eweight);
        check_flag(&retval, "ARKodeGetErrWeights", 1);
        retval = ARKodeGetEstLocalErrors(solverMem, ele);
        check_flag(&retval, "ARKodeGetEstLocalErrors ", 1);
        std::string logstr = "Error Weight\tEstimated Local Errors\n";
        for (index_t kk = 0; kk < svsize; ++kk) {
            std::format_to(
                std::back_inserter(logstr), "{}:{:f}\t{:f}\n", kk, ewdata[kk], eldata[kk]);
        }

        if (sobj != nullptr) {
            //   sobj->log (sobj, logLevel, logstr);
        } else {
            std::cout << '\n' << logstr;
        }
        NVECTOR_DESTROY(use_omp, eweight);
        NVECTOR_DESTROY(use_omp, ele);
    }

    static const std::map<int, std::string> arkodeRetCodes{
        {ARK_MEM_NULL, "The solver memory argument was NULL"},
        {ARK_ILL_INPUT, "One of the function inputs is illegal"},
        {ARK_NO_MALLOC, "The solver memory was not allocated by a call to CVodeMalloc"},
        {ARK_TOO_MUCH_WORK, "The solver took the maximum internal steps but could not reach tout"},
        {ARK_TOO_MUCH_ACC,
         "The solver could not satisfy the accuracy demanded by the user for some internal step"},
        {ARK_TOO_CLOSE, "t0 and tout are too close and user didn't specify a step size"},
        {ARK_LINIT_FAIL, "The linear solver's initialization function failed"},
        {ARK_LSETUP_FAIL, "The linear solver's setup function failed in an unrecoverable manner"},
        {ARK_LSOLVE_FAIL, "The linear solver's solve function failed in an unrecoverable manner"},
        {ARK_ERR_FAILURE, "The error test occurred too many times"},
        {ARK_MEM_FAIL, "A memory allocation failed"},
        {ARK_CONV_FAILURE, "convergence test failed too many times"},
        {ARK_BAD_T, "The time t is outside the last step taken"},
        {ARK_FIRST_RHSFUNC_ERR,
         "The user - provided derivative function failed recoverably on the first call"},
        {ARK_REPTD_RHSFUNC_ERR,
         "convergence test failed with repeated recoverable errors in the derivative function"},
        {ARK_RTFUNC_FAIL, "The rootfinding function failed in an unrecoverable manner"},
        {ARK_UNREC_RHSFUNC_ERR,
         "The user-provided right hand side function repeatedly returned a recoverable error "
         "flag, but the solver was unable to recover"},
        {ARK_BAD_K, "Bad K"},
        {ARK_BAD_DKY, "Bad DKY"},

    };

    void arkodeInterface::initialize(double time0)
    {
        if (!flags[allocated_flag]) {
            throw(InvalidSolverOperation());
        }
        // ARKStep is allocated before the model supplies its initial state.
        solverCallCount = jacCallCount = funcCallCount = rootCallCount = 0;
        sobj->guessCurrentValue(time0, state_data(), deriv_data(), mode);
        int retval = ARKodeSetUserData(solverMem, this);
        check_flag(&retval, "ARKodeSetUserData", 1);
        retval = ARKStepReInit(solverMem, arkodeFunc, nullptr, time0, state);
        check_flag(&retval, "ARKStepReInit", 1);
        applyArkodeOptions();

        rootsfound.assign(rootCount, 0);
        retval = ARKodeRootInit(solverMem, rootCount, rootCount > 0 ? arkodeRootFunc : nullptr);
        check_flag(&retval, "ARKodeRootInit", 1);

        N_VConst(tolerance, abstols);

        retval = ARKodeSVtolerances(solverMem, tolerance / 100, abstols);
        check_flag(&retval, "ARKodeSVtolerances", 1);

        retval = ARKodeSetMaxNumSteps(solverMem, max_iterations);
        check_flag(&retval, "ARKodeSetMaxNumSteps", 1);

        if (maxStep > 0.0) {
            retval = ARKodeSetMaxStep(solverMem, maxStep);
            check_flag(&retval, "ARKodeSetMaxStep", 1);
        }
        if (minStep > 0.0) {
            retval = ARKodeSetMinStep(solverMem, minStep);
            check_flag(&retval, "ARKodeSetMinStep", 1);
        }
        if (step > 0.0) {
            retval = ARKodeSetInitStep(solverMem, step);
            check_flag(&retval, "ARKodeSetInitStep", 1);
        }
        setConstraints();
        solveTime = time0;
        flags.set(initialized_flag);
    }

    void arkodeInterface::sparseReInit(sparse_reinit_modes sparseReinitMode)
    {
        KLUReInit(sparseReinitMode);
    }

    void arkodeInterface::setRootFinding(count_t numRoots)
    {
        if (numRoots != static_cast<count_t>(rootsfound.size())) {
            rootsfound.resize(numRoots);
        }
        rootCount = numRoots;
        int retval = ARKodeRootInit(solverMem, numRoots, arkodeRootFunc);
        check_flag(&retval, "ARKodeRootInit", 1);
    }

    void arkodeInterface::getCurrentData()
    {
        /*
        int retval = CVodeGetConsistentIC(solverMem, state, deriv);
        if (check_flag(&retval, "CVodeGetConsistentIC", 1))
        {
        return(retval);
        }
        */
    }

    int arkodeInterface::solve(double tStop, double& tReturn, step_mode stepMode)
    {
        // assert (rootCount == sobj->rootSize (mode));
        ++solverCallCount;
        icCount = 0;
        double tret;
        int retval = ARKodeEvolve(solverMem,
                                  tStop,
                                  state,
                                  &tret,
                                  (stepMode == step_mode::normal) ? ARK_NORMAL : ARK_ONE_STEP);
        tReturn = tret;
        solveTime = tret;
        check_flag(&retval, "ARKodeEvolve", 1, false);

        if (retval == ARK_SUCCESS || retval == ARK_TSTOP_RETURN) {
            int dkyRet = ARKodeGetDky(solverMem, tret, 1, dstate_dt);
            check_flag(&dkyRet, "ARKodeGetDky", 1);
        }

        if (retval == ARK_ROOT_RETURN) {
            retval = SOLVER_ROOT_FOUND;
        }
        return retval;
    }

    void arkodeInterface::getRoots()
    {
        int ret = ARKodeGetRootInfo(solverMem, rootsfound.data());
        check_flag(&ret, "ARKodeGetRootInfo", 1);
    }

    void arkodeInterface::loadMaskElements()
    {
        std::vector<double> mStates(svsize, 0.0);
        //    sobj->getVoltageStates (mStates.data (), mode);
        //   sobj->getAngleStates (mStates.data (), mode);
        maskElements = gmlc::utilities::vecFindgt<double, index_t>(mStates, 0.5);
        tempState.resize(svsize);
        double* lstate = NV_DATA_S(state);
        for (auto& v : maskElements) {
            tempState[v] = lstate[v];
        }
    }

    // CVode C Functions
    int arkodeFunc(sunrealtype time, N_Vector state, N_Vector dstate_dt, void* user_data)
    {
        auto sd = reinterpret_cast<arkodeInterface*>(user_data);
        sd->funcCallCount++;
        if (sd->mode.pairedOffsetIndex != kNullLocation) {
            int ret = sd->sobj->dynAlgebraicSolve(time,
                                                  NVECTOR_DATA(sd->use_omp, state),
                                                  NVECTOR_DATA(sd->use_omp, dstate_dt),
                                                  sd->mode);
            if (ret < FUNCTION_EXECUTION_SUCCESS) {
                return ret;
            }
        }
        int ret = sd->sobj->derivativeFunction(time,
                                               NVECTOR_DATA(sd->use_omp, state),
                                               NVECTOR_DATA(sd->use_omp, dstate_dt),
                                               sd->mode);

        if (sd->flags[fileCapture_flag]) {
            if (!sd->stateFile.empty()) {
                //      writeVector (time, STATE_INFORMATION, sd->funcCallCount,
                //      sd->mode.offsetIndex, sd->svsize,
                //                  NVECTOR_DATA (sd->use_omp, state), sd->stateFile,
                //                  (sd->funcCallCount != 1));
                //      writeVector (time, DERIVATIVE_INFORMATION, sd->funcCallCount,
                //      sd->mode.offsetIndex, sd->svsize,
                //                  NVECTOR_DATA (sd->use_omp, dstate_dt), sd->stateFile);
            }
        }
        return ret;
    }

    int arkodeRootFunc(sunrealtype time, N_Vector state, sunrealtype* gout, void* user_data)
    {
        auto sd = reinterpret_cast<arkodeInterface*>(user_data);
        sd->sobj->rootFindingFunction(
            time, NVECTOR_DATA(sd->use_omp, state), sd->deriv_data(), gout, sd->mode);

        return FUNCTION_EXECUTION_SUCCESS;
    }

    int arkodeJac(sunrealtype time,
                  N_Vector state,
                  N_Vector dstate_dt,
                  SUNMatrix J,
                  void* user_data,
                  N_Vector tmp1,
                  N_Vector tmp2,
                  N_Vector /*tmp3*/)
    {
        return sundialsJac(time, 0.0, state, dstate_dt, J, user_data, tmp1, tmp2);
    }

}  // namespace solvers
}  // namespace griddyn

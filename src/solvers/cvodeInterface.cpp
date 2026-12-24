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

#include "cvodeInterface.h"

#include "gmlc/utilities/stringOps.h"
#include "gmlc/utilities/vectorOps.hpp"

#include <cvode/cvode.h>
#include <cvode/cvode_ls.h>

#ifdef KLU_ENABLE
#    include <sunlinsol/sunlinsol_klu.h>
#endif

#include <algorithm>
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
    int cvodeFunc(sunrealtype time, N_Vector state, N_Vector dstate_dt, void* user_data);

    int cvodeJac(sunrealtype time,
                 N_Vector state,
                 N_Vector dstate_dt,
                 SUNMatrix J,
                 void* user_data,
                 N_Vector tmp1,
                 N_Vector tmp2,
                 N_Vector tmp3);

    int cvodeRootFunc(sunrealtype time, N_Vector state, sunrealtype* gout, void* user_data);

    cvodeInterface::cvodeInterface(const std::string& objName): sundialsInterface(objName)
    {
        mode.dynamic = true;
        mode.differential = true;
        mode.algebraic = false;
        max_iterations = 1500;
    }

    cvodeInterface::cvodeInterface(SolvableObject* solveObj, const SolverMode& sMode):
        sundialsInterface(solveObj, sMode)
    {
        mode.dynamic = true;
        mode.differential = true;
        mode.algebraic = false;
        max_iterations = 1500;
    }

    cvodeInterface::~cvodeInterface()
    {
        // clear variables for CVode to use
        if (solverMem != nullptr) {
            CVodeFree(&solverMem);
        }
    }

    std::unique_ptr<SolverInterface> cvodeInterface::clone(bool fullCopy) const
    {
        std::unique_ptr<SolverInterface> si = std::make_unique<cvodeInterface>();
        cvodeInterface::cloneTo(si.get(), fullCopy);
        return si;
    }

    void cvodeInterface::cloneTo(SolverInterface* si, bool fullCopy) const
    {
        auto ai = dynamic_cast<cvodeInterface*>(si);
        if (ai != nullptr) {
            ai->maxStep = maxStep;
            ai->minStep = minStep;
            ai->step = step;
        }
        sundialsInterface::cloneTo(si, fullCopy);
    }

    void cvodeInterface::allocate(count_t stateCount, count_t numRoots)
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
            CVodeFree(&(solverMem));
        }
        freeLinearSolver();
        solverMem = CVodeCreate(flags[use_bdf_flag] ? CV_BDF : CV_ADAMS, ctx);
        check_flag(solverMem, "CVodeCreate", 0);

        sundialsInterface::allocate(stateCount, numRoots);
    }

    void cvodeInterface::setMaxNonZeros(count_t nonZeroCount)
    {
        sundialsInterface::setMaxNonZeros(nonZeroCount);
        a1.reserve(nonZeroCount);
        a1.clear();
    }

    void cvodeInterface::set(const std::string& param, const std::string& val)
    {
        if (param.empty() || param[0] == '#') {
        } else {
            SolverInterface::set(param, val);
        }
    }

    void cvodeInterface::set(const std::string& param, double val)
    {
        if (param == "maxiterations") {
            SolverInterface::set(param, val);
            if (flags[initialized_flag]) {
                int retval = CVodeSetMaxNumSteps(solverMem, max_iterations);
                check_flag(&retval, "CVodeSetMaxNumSteps", 1);
            }
            return;
        }
        bool checkStepUpdate = false;
        if (param == "step") {
            if (maxStep < 0 || maxStep == step) {
                maxStep = val;
            }
            step = val;
            checkStepUpdate = true;
        } else if (param == "initialstep" || param == "initstep") {
            step = val;
            checkStepUpdate = true;
        } else if (param == "maxstep") {
            maxStep = val;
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
                    CVodeSetMaxStep(solverMem, maxStep);
                }
                if (minStep >= 0.0) {
                    CVodeSetMinStep(solverMem, minStep);
                }
                if (step > 0.0) {
                    CVodeSetInitStep(solverMem, step);
                }
            }
        }
    }

    double cvodeInterface::get(const std::string& param) const
    {
        long val = -1;
        if ((param == "resevals") || (param == "iterationcount")) {
            if (flags[initialized_flag]) {
                CVodeGetNumRhsEvals(solverMem, &val);
            }
        } else if (param == "iccount") {
            val = icCount;
        } else if (param == "jac calls") {
            if (flags[initialized_flag]) {
                CVodeGetNumJacEvals(solverMem, &val);
            }
        } else {
            return sundialsInterface::get(param);
        }

        return static_cast<double>(val);
    }

    // output solver stats
    void cvodeInterface::logSolverStats([[maybe_unused]] solver_print_level logLevel,
                                        bool /*iconly*/) const
    {
        if (!flags[initialized_flag]) {
            return;
        }
        long nni = 0;
        int klast, kcur;
        long nst, nre, netf, ncfn, nge;
        sunrealtype tolsfac, hlast, hcur;

        int retval = CVodeGetNumRhsEvals(solverMem, &nre);
        check_flag(&retval, "CVodeGetNumRhsEvals", 1);
        retval = CVodeGetNumNonlinSolvIters(solverMem, &nni);
        check_flag(&retval, "CVodeGetNumNonlinSolvIters", 1);
        retval = CVodeGetNumNonlinSolvConvFails(solverMem, &ncfn);
        check_flag(&retval, "CVodeGetNumNonlinSolvConvFails", 1);

        retval = CVodeGetNumSteps(solverMem, &nst);
        check_flag(&retval, "CVodeGetNumSteps", 1);
        retval = CVodeGetNumErrTestFails(solverMem, &netf);
        check_flag(&retval, "CVodeGetNumErrTestFails", 1);

        retval = CVodeGetNumGEvals(solverMem, &nge);
        check_flag(&retval, "CVodeGetNumGEvals", 1);
        CVodeGetCurrentOrder(solverMem, &kcur);
        check_flag(&retval, "VodeGetCurrentOrder", 1);
        CVodeGetCurrentStep(solverMem, &hcur);
        check_flag(&retval, "CVodeGetCurrentStep", 1);
        CVodeGetLastOrder(solverMem, &klast);
        check_flag(&retval, " CVodeGetLastOrder", 1);
        CVodeGetLastStep(solverMem, &hlast);
        check_flag(&retval, "CVodeGetLastStep", 1);
        CVodeGetTolScaleFactor(solverMem, &tolsfac);
        check_flag(&retval, "CVodeGetTolScaleFactor", 1);

        const auto logstr = std::format("CVode Run Statistics: \n"
                                        "Number of steps                    = {}\n"
                                        "Number of residual evaluations     = {}\n"
                                        "Number of Jacobian evaluations     = {}\n"
                                        "Number of nonlinear iterations     = {}\n"
                                        "Number of error test failures      = {}\n"
                                        "Number of nonlinear conv. failures = {}\n"
                                        "Number of root fn. evaluations     = {}\n"
                                        "Current order used                 = {}\n"
                                        "Current step                       = {:f}\n"
                                        "Last order used                    = {}\n"
                                        "Last step                          = {:f}\n"
                                        "Tolerance scale factor             = {:f}\n",
                                        nst,
                                        nre,
                                        jacCallCount,
                                        nni,
                                        netf,
                                        ncfn,
                                        nge,
                                        kcur,
                                        hcur,
                                        klast,
                                        hlast,
                                        tolsfac);

        if (sobj != nullptr) {
            //  sobj->log (sobj, logLevel, logstr);
        } else {
            std::cout << '\n' << logstr;
        }
    }

    void cvodeInterface::logErrorWeights([[maybe_unused]] solver_print_level logLevel) const
    {
        N_Vector eweight = NVECTOR_NEW(use_omp, svsize, ctx);
        N_Vector ele = NVECTOR_NEW(use_omp, svsize, ctx);
        sunrealtype* eldata = NVECTOR_DATA(use_omp, ele);
        sunrealtype* ewdata = NVECTOR_DATA(use_omp, eweight);
        int retval = CVodeGetErrWeights(solverMem, eweight);
        check_flag(&retval, "CVodeGetErrWeights", 1);
        retval = CVodeGetEstLocalErrors(solverMem, ele);
        check_flag(&retval, "CVodeGetEstLocalErrors", 1);
        std::string logstr = "Error Weight\tEstimated Local Errors\n";
        for (index_t kk = 0; kk < svsize; ++kk) {
            std::format_to(
                std::back_inserter(logstr), "{}:{:f}\t{:f}\n", kk, ewdata[kk], eldata[kk]);
        }

        if (sobj != nullptr) {
            // sobj->log (sobj, logLevel, logstr);
        } else {
            std::cout << '\n' << logstr;
        }
        NVECTOR_DESTROY(use_omp, eweight);
        NVECTOR_DESTROY(use_omp, ele);
    }

    static const std::map<int, std::string> cvodeRetCodes{
        {CV_MEM_NULL, "The solver memory argument was NULL"},
        {CV_ILL_INPUT, "One of the function inputs is illegal"},
        {CV_NO_MALLOC, "The solver memory was not allocated by a call to CVodeMalloc"},
        {CV_TOO_MUCH_WORK, "The solver took mxstep internal steps but could not reach tout"},
        {CV_TOO_MUCH_ACC,
         "The solver could not satisfy the accuracy demanded by the user for some internal step"},
        {CV_TOO_CLOSE, "t0 and tout are too close and user didn't specify a step size"},
        {CV_LINIT_FAIL, "The linear solver's initialization function failed"},
        {CV_LSETUP_FAIL, "The linear solver's setup function failed in an unrecoverable manner"},
        {CV_LSOLVE_FAIL, "The linear solver's solve function failed in an unrecoverable manner"},
        {CV_ERR_FAILURE, "The error test occurred too many times"},
        {CV_MEM_FAIL, "A memory allocation failed"},
        {CV_CONV_FAILURE, "convergence test failed too many times"},
        {CV_BAD_T, "The time t is outside the last step taken"},
        {CV_FIRST_RHSFUNC_ERR,
         "The user - provided rhs function failed recoverably on the first call"},
        {CV_REPTD_RHSFUNC_ERR,
         "convergence test failed with repeated recoverable errors in the rhs function"},
        {CV_RTFUNC_FAIL, "The rootFinding function failed in an unrecoverable manner"},
        {CV_UNREC_RHSFUNC_ERR,
         "The user-provided right hand side function repeatedly returned a recoverable error "
         "flag, but the solver was unable to recover"},
        {CV_BAD_K, "Bad K"},
        {CV_BAD_DKY, "Bad DKY"},
    };

    void cvodeInterface::initialize(double time0)
    {
        if (!flags[allocated_flag]) {
            throw(InvalidSolverOperation());
        }

        maxNNZ = std::max(maxNNZ, sobj->jacobianSize(mode));
        solverCallCount = jacCallCount = funcCallCount = rootCallCount = 0;

        int retval = CVodeSetUserData(solverMem, this);
        check_flag(&retval, "CVodeSetUserData", 1);

        // guessState an initial condition
        sobj->guessCurrentValue(time0, state_data(), deriv_data(), mode);

        const bool wasInitialized = flags[initialized_flag];
        retval = wasInitialized ? CVodeReInit(solverMem, time0, state) :
                                  CVodeInit(solverMem, cvodeFunc, time0, state);
        check_flag(&retval, "CVodeInit", 1);

        rootsfound.assign(rootCount, 0);
        retval = CVodeRootInit(solverMem, rootCount, rootCount > 0 ? cvodeRootFunc : nullptr);
        check_flag(&retval, "CVodeRootInit", 1);

        N_VConst(tolerance, abstols);

        retval = CVodeSVtolerances(solverMem, tolerance / 100, abstols);
        check_flag(&retval, "CVodeSVtolerances", 1);

        retval = CVodeSetMaxNumSteps(solverMem, max_iterations);
        check_flag(&retval, "CVodeSetMaxNumSteps", 1);

        if (!wasInitialized) {
            freeLinearSolver();
#ifdef KLU_ENABLE
            if (flags[dense_flag]) {
                J = SUNDenseMatrix(svsize, svsize, ctx);
                check_flag(J, "SUNDenseMatrix", 0);
                /* Create KLU solver object */
                LS = SUNLinSol_Dense(state, J, ctx);
                check_flag(LS, "SUNDenseLinearSolver", 0);
            } else {
                /* Create sparse SUNMatrix */
                J = SUNSparseMatrix(svsize, svsize, maxNNZ, CSR_MAT, ctx);
                check_flag(J, "SUNSparseMatrix", 0);

                /* Create KLU solver object */
                LS = SUNLinSol_KLU(state, J, ctx);
                check_flag(LS, "SUNKLU", 0);
            }
#else
            J = SUNDenseMatrix(svsize, svsize, ctx);
            check_flag(J, "SUNSparseMatrix", 0);
            /* Create Dense solver object */
            LS = SUNLinSol_Dense(state, J, ctx);
            check_flag(LS, "SUNDenseLinearSolver", 0);
#endif

            retval = CVodeSetLinearSolver(solverMem, LS, J);

            check_flag(&retval, "CVodeSetLinearSolver", 1);

            retval = CVodeSetJacFn(solverMem, cvodeJac);
            check_flag(&retval, "CVodeSetJacFn", 1);
        }

        retval = CVodeSetMaxNonlinIters(solverMem, 20);
        check_flag(&retval, "CVodeSetMaxNonlinIters", 1);

        if (maxStep > 0.0) {
            retval = CVodeSetMaxStep(solverMem, maxStep);
            check_flag(&retval, "CVodeSetMaxStep", 1);
        }
        if (minStep > 0.0) {
            retval = CVodeSetMinStep(solverMem, minStep);
            check_flag(&retval, "CVodeSetMinStep", 1);
        }
        if (step > 0.0) {
            retval = CVodeSetInitStep(solverMem, step);
            check_flag(&retval, "CVodeSetInitStep", 1);
        }
        setConstraints();

        solveTime = time0;
        flags.set(initialized_flag);
    }

    void cvodeInterface::sparseReInit(sparse_reinit_modes reInitMode)
    {
        KLUReInit(reInitMode);
    }

    void cvodeInterface::setRootFinding(count_t numRoots)
    {
        if (numRoots != static_cast<index_t>(rootsfound.size())) {
            rootsfound.resize(numRoots);
        }
        rootCount = numRoots;
        int retval = CVodeRootInit(solverMem, numRoots, cvodeRootFunc);
        check_flag(&retval, "CVodeRootInit", 1);
    }

    void cvodeInterface::getCurrentData()
    {
        /*
        int retval = CVodeGetConsistentIC(solverMem, state, deriv);
        if (check_flag(&retval, "CVodeGetConsistentIC", 1))
        {
                return(retval);
        }
        */
    }

    int cvodeInterface::solve(double tStop, double& tReturn, step_mode stepMode)
    {
        // assert (rootCount == sobj->rootSize (mode));
        ++solverCallCount;
        icCount = 0;

        double tret;
        int retval = CVode(solverMem,
                           tStop,
                           state,
                           &tret,
                           (stepMode == step_mode::normal) ? CV_NORMAL : CV_ONE_STEP);
        tReturn = tret;
        solveTime = tret;
        check_flag(&retval, "CVodeSolve", 1, false);
        if (retval == CV_ROOT_RETURN) {
            retval = SOLVER_ROOT_FOUND;
        }
        if (retval == CV_SUCCESS || retval == CV_TSTOP_RETURN) {
            int dkyRet = CVodeGetDky(solverMem, tret, 1, dstate_dt);
            check_flag(&dkyRet, "CVodeGetDky", 1);
        }
        return retval;
    }

    void cvodeInterface::getRoots()
    {
        int ret = CVodeGetRootInfo(solverMem, rootsfound.data());
        check_flag(&ret, "CVodeGetRootInfo", 1);
    }

    void cvodeInterface::loadMaskElements()
    {
        std::vector<double> mStates(svsize, 0.0);
        //  sobj->getVoltageStates (mStates.data (), mode);
        //  sobj->getAngleStates (mStates.data (), mode);
        maskElements = gmlc::utilities::vecFindgt<double, index_t>(mStates, 0.5);
        tempState.resize(svsize);
        double* lstate = NV_DATA_S(state);
        for (auto& v : maskElements) {
            tempState[v] = lstate[v];
        }
    }

    // CVode C Functions
    int cvodeFunc(sunrealtype time, N_Vector state, N_Vector dstate_dt, void* user_data)
    {
        auto sd = reinterpret_cast<cvodeInterface*>(user_data);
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
                //   writeVector (time, STATE_INFORMATION, sd->funcCallCount, sd->mode.offsetIndex,
                //   sd->svsize,
                //               NVECTOR_DATA (sd->use_omp, state), sd->stateFile,
                //               (sd->funcCallCount != 1));
                //  writeVector (time, DERIVATIVE_INFORMATION, sd->funcCallCount,
                //  sd->mode.offsetIndex, sd->svsize,
                //              NVECTOR_DATA (sd->use_omp, dstate_dt), sd->stateFile);
            }
        }

        return ret;
    }

    int cvodeRootFunc(sunrealtype time, N_Vector state, sunrealtype* gout, void* user_data)
    {
        auto sd = reinterpret_cast<cvodeInterface*>(user_data);
        sd->sobj->rootFindingFunction(
            time, NVECTOR_DATA(sd->use_omp, state), sd->deriv_data(), gout, sd->mode);

        return FUNCTION_EXECUTION_SUCCESS;
    }

    int cvodeJac(sunrealtype time,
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

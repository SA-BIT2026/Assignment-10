/**
 * AEMgr.cpp
 * @author kisslune
 */

#include "AELib.h"
#include "Util/Options.h"
#include "Util/WorkList.h"

using namespace SVF;
using namespace SVFUtil;

/// Abstract state updates on an AddrStmt
void AbstractExecution::updateStateOnAddr(const AddrStmt *addr)
{
    const ICFGNode *node = addr->getICFGNode();
    AbstractState &as = getAbsStateFromTrace(node);
    as.initObjVar(SVFUtil::cast<ObjVar>(addr->getRHSVar()));
    as[addr->getLHSVarID()] = as[addr->getRHSVarID()];
}


void AbstractExecution::updateStateOnCopy(const CopyStmt *copy)
{
    const ICFGNode *node = copy->getICFGNode();
    AbstractState &as = getAbsStateFromTrace(node);
    auto lhs = copy->getLHSVarID();
    auto rhs = copy->getRHSVarID();

    switch (copy->getCopyKind())
    {
        case CopyStmt::COPYVAL:
        case CopyStmt::BITCAST:
            as[lhs] = as[rhs];
            break;
        case CopyStmt::ZEXT:
        case CopyStmt::SEXT:
        case CopyStmt::TRUNC:
        case CopyStmt::FPTOSI:
        case CopyStmt::FPTOUI:
        case CopyStmt::SITOFP:
        case CopyStmt::UITOFP:
        case CopyStmt::FPTRUNC:
            as[lhs] = as[rhs].getInterval();
            break;
        case CopyStmt::PTRTOINT:
            as[lhs] = IntervalValue::top();
            break;
        case CopyStmt::INTTOPTR:
            break;
        default:
            as[lhs] = as[rhs];
            break;
    }
}


void AbstractExecution::updateStateOnStore(const StoreStmt *store)
{
    const ICFGNode *node = store->getICFGNode();
    AbstractState &as = getAbsStateFromTrace(node);
    auto lhs = store->getLHSVarID();
    auto rhs = store->getRHSVarID();
    as.storeValue(lhs, as[rhs]);
}


void AbstractExecution::updateStateOnLoad(const LoadStmt *load)
{
    const ICFGNode *node = load->getICFGNode();
    AbstractState &as = getAbsStateFromTrace(node);
    auto lhs = load->getLHSVarID();
    auto rhs = load->getRHSVarID();
    as[lhs] = as.loadValue(rhs);
}


void AbstractExecution::updateStateOnGep(const GepStmt *gep)
{
    AbstractState &as = getAbsStateFromTrace(gep->getICFGNode());
    u32_t rhs = gep->getRHSVarID();
    u32_t lhs = gep->getLHSVarID();
    IntervalValue offsetPair = as.getElementIndex(gep);
    AbstractValue gepAddrs;
    APOffset lb = offsetPair.lb().getIntNumeral() < Options::MaxFieldLimit()
                  ? offsetPair.lb().getIntNumeral() : Options::MaxFieldLimit();
    APOffset ub = offsetPair.ub().getIntNumeral() < Options::MaxFieldLimit()
                  ? offsetPair.ub().getIntNumeral() : Options::MaxFieldLimit();
    for (APOffset i = lb; i <= ub; i++)
        gepAddrs.join_with(as.getGepObjAddrs(rhs, IntervalValue(i)));
    as[lhs] = gepAddrs;
}


void AbstractExecution::updateStateOnPhi(const PhiStmt *phi)
{
    const ICFGNode *icfgNode = phi->getICFGNode();
    AbstractState &as = getAbsStateFromTrace(icfgNode);
    u32_t res = phi->getResID();
    auto rhs = AbstractValue();

    for (u32_t i = 0; i < phi->getOpVarNum(); i++)
    {
        NodeID curId = phi->getOpVarID(i);
        const ICFGNode *opICFGNode = phi->getOpICFGNode(i);
        auto it = postAbsTrace.find(opICFGNode);
        if (it == postAbsTrace.end())
            continue;
        AbstractState &opAs = it->second;
        const ICFGEdge *edge = icfg->getICFGEdge(opICFGNode, icfgNode, ICFGEdge::IntraCF);
        if (edge)
        {
            const IntraCFGEdge *intraEdge = SVFUtil::cast<IntraCFGEdge>(edge);
            if (intraEdge->getCondition())
            {
                if (isBranchFeasible(intraEdge, opAs))
                    rhs.join_with(opAs[curId]);
            }
            else
                rhs.join_with(opAs[curId]);
        }
        else
            rhs.join_with(opAs[curId]);
    }
    as[res] = rhs;
}


/// You are required to handle predicates (The program is assumed to have signed ints and also interger-overflow-free),
/// including Add, FAdd, Sub, FSub, Mul, FMul, SDiv, FDiv, UDiv, SRem, FRem, URem
void AbstractExecution::updateStateOnBinary(const BinaryOPStmt *binary)
{
    const ICFGNode *node = binary->getICFGNode();
    AbstractState &as = getAbsStateFromTrace(node);
    u32_t op0 = binary->getOpVarID(0);
    u32_t op1 = binary->getOpVarID(1);
    u32_t res = binary->getResID();
    if (!as.inVarToValTable(op0)) as[op0] = IntervalValue::top();
    if (!as.inVarToValTable(op1)) as[op1] = IntervalValue::top();
    IntervalValue &lhs = as[op0].getInterval(), &rhs = as[op1].getInterval();
    IntervalValue resVal;
    auto opCode = binary->getOpcode();

    if (opCode == BinaryOPStmt::Add || opCode == BinaryOPStmt::FAdd)
    {
        resVal = lhs + rhs;
    }
    else if (opCode == BinaryOPStmt::Sub || opCode == BinaryOPStmt::FSub)
    {
        resVal = lhs - rhs;
    }
    else if (opCode == BinaryOPStmt::Mul || opCode == BinaryOPStmt::FMul)
    {
        resVal = lhs * rhs;
    }
    else if (opCode == BinaryOPStmt::SDiv || opCode == BinaryOPStmt::FDiv || opCode == BinaryOPStmt::UDiv)
    {
        resVal = lhs / rhs;
    }
    else if (opCode == BinaryOPStmt::SRem || opCode == BinaryOPStmt::FRem || opCode == BinaryOPStmt::URem)
    {
        resVal = lhs % rhs;
    }
    else if (opCode == BinaryOPStmt::Xor)
    {
        resVal = lhs ^ rhs;
    }
    else if (opCode == BinaryOPStmt::And)
    {
        resVal = lhs & rhs;
    }
    else if (opCode == BinaryOPStmt::Or)
    {
        resVal = lhs | rhs;
    }
    else if (opCode == BinaryOPStmt::Shl)
    {
        resVal = lhs << rhs;
    }
    else if (opCode == BinaryOPStmt::AShr || opCode == BinaryOPStmt::LShr)
    {
        resVal = lhs >> rhs;
    }
    as[res] = resVal;
}

/// Handle cycle WTO
void AbstractExecution::handleCycleWTO(const ICFGCycleWTO *cycle)
{
    const ICFGNode *cycle_head = cycle->head()->getICFGNode();
    // Widen until the head stops growing, then narrow back to a fixpoint.
    bool increasing = true;
    for (u32_t cur_iter = 0;; cur_iter++)
    {
        if (cur_iter >= Options::WidenDelay())
        {
            AbstractState prev_head_state = postAbsTrace[cycle_head];
            handleSingletonWTO(cycle->head());
            AbstractState cur_head_state = postAbsTrace[cycle_head];
            if (increasing)
            {
                postAbsTrace[cycle_head] = prev_head_state.widening(cur_head_state);
                if (postAbsTrace[cycle_head] == prev_head_state)
                {
                    increasing = false;
                    continue;
                }
            }
            else
            {
                postAbsTrace[cycle_head] = prev_head_state.narrowing(cur_head_state);
                if (postAbsTrace[cycle_head] == prev_head_state)
                    break;
            }
        }
        else
        {
            handleSingletonWTO(cycle->head());
        }
        handleWTOComponents(cycle->getWTOComponents());
    }
}

/// Abstract state updates on an CallPE
void AbstractExecution::updateStateOnCall(const CallPE *call)
{
    const ICFGNode *node = call->getICFGNode();
    AbstractState &as = getAbsStateFromTrace(node);
    NodeID lhs = call->getLHSVarID();
    NodeID rhs = call->getRHSVarID();
    as[lhs] = as[rhs];
}

/// Abstract state updates on an RetPE
void AbstractExecution::updateStateOnRet(const RetPE *retPE)
{
    const ICFGNode *node = retPE->getICFGNode();
    AbstractState &as = getAbsStateFromTrace(node);
    NodeID lhs = retPE->getLHSVarID();
    NodeID rhs = retPE->getRHSVarID();
    as[lhs] = as[rhs];
}

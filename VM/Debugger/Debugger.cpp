#include "Debugger.hpp"

#include <algorithm>
#include <filesystem>
#include <utility>

namespace wobble
{
std::string DebuggerController::normalizeFile(const std::string& file)
{
    if (file.empty()) return {};
    std::error_code error;
    auto path = std::filesystem::weakly_canonical(file, error);
    if (error) path = std::filesystem::absolute(file, error).lexically_normal();
    return path.generic_string();
}

std::uint32_t DebuggerController::addBreakpoint(std::string file,const std::uint32_t line,
    std::string condition,const std::uint64_t ignoreCount)
{
    std::lock_guard lock(mutex_);
    const auto id = nextBreakpointId_++;
    auto normalized=normalizeFile(file);normalizedFiles_[file]=normalized;
    breakpoints_.push_back({id,std::move(normalized),line,true,std::move(condition),0,ignoreCount});
    instructionChecksEnabled_.store(true,std::memory_order_release);
    return id;
}

bool DebuggerController::removeBreakpoint(const std::uint32_t id)
{
    std::lock_guard lock(mutex_);
    const auto found=std::find_if(breakpoints_.begin(),breakpoints_.end(),[id](const auto& bp){return bp.id==id;});
    if(found==breakpoints_.end())return false;
    breakpoints_.erase(found);
    instructionChecksEnabled_.store(!breakpoints_.empty(),std::memory_order_release);
    return true;
}

bool DebuggerController::setBreakpointEnabled(const std::uint32_t id,const bool enabled)
{
    std::lock_guard lock(mutex_);
    const auto found=std::find_if(breakpoints_.begin(),breakpoints_.end(),[id](const auto& bp){return bp.id==id;});
    if(found==breakpoints_.end())return false;
    found->enabled=enabled;return true;
}

std::vector<DebugBreakpoint> DebuggerController::breakpoints() const
{ std::lock_guard lock(mutex_);return breakpoints_; }

void DebuggerController::clearBreakpointCounters()
{ std::lock_guard lock(mutex_);for(auto& breakpoint:breakpoints_)breakpoint.hitCount=0; }

void DebuggerController::resetForRestart()
{
    std::lock_guard lock(mutex_);
    for(auto& breakpoint:breakpoints_)breakpoint.hitCount=0;
    state_=DebuggerState::Ready;restartRequested_=false;resumeReady_=false;stepMode_=DebugAction::Continue;
    instructionTick_=0;stepAfterTick_=0;hasLastBreakpointPoint_=false;pendingBreakpointPause_=false;
    lastBreakpointFile_.clear();pendingBreakpointFile_.clear();
    pauseRequested_.store(false,std::memory_order_release);snapshot_=DebugSnapshot{};condition_.notify_all();
    instructionChecksEnabled_.store(!breakpoints_.empty(),std::memory_order_release);
}

void DebuggerController::setPauseHandler(PauseHandler handler)
{ std::lock_guard lock(mutex_);pauseHandler_=std::move(handler); }

void DebuggerController::requestPause() noexcept
{ pauseRequested_.store(true,std::memory_order_release); }

void DebuggerController::resume(const DebugAction action)
{
    std::lock_guard lock(mutex_);
    if(state_!=DebuggerState::Paused)return;
    resumedAction_=action;resumeReady_=true;
    instructionChecksEnabled_.store(action!=DebugAction::Continue||!breakpoints_.empty(),std::memory_order_release);
    condition_.notify_all();
}

bool DebuggerController::waitUntilPaused(const std::chrono::milliseconds timeout)
{
    std::unique_lock lock(mutex_);
    return condition_.wait_for(lock,timeout,[this]{return state_==DebuggerState::Paused||
        state_==DebuggerState::Terminated||state_==DebuggerState::Stopped||state_==DebuggerState::Exception;}) &&
        state_==DebuggerState::Paused;
}

DebuggerState DebuggerController::state() const noexcept
{ std::lock_guard lock(mutex_);return state_; }

DebugSnapshot DebuggerController::snapshot() const
{ std::lock_guard lock(mutex_);return snapshot_; }

bool DebuggerController::restartRequested() const noexcept
{ std::lock_guard lock(mutex_);return restartRequested_; }

bool DebuggerController::shouldPause(const DebugExecutionPoint& point,
                                     const ConditionEvaluator& evaluateCondition)
{
    const bool requested=pauseRequested_.exchange(false,std::memory_order_acq_rel);
    if(!requested&&!instructionChecksEnabled_.load(std::memory_order_acquire))return false;
    std::vector<std::pair<std::size_t,std::string>> conditions;
    bool lineBreakpoint=false;
    {
        std::lock_guard lock(mutex_);
        ++instructionTick_;
        if(stepMode_!=DebugAction::Continue&&instructionTick_>=stepAfterTick_)
        {
            const bool shallStepInto=stepMode_==DebugAction::StepInto;
            const bool shallStepOver=stepMode_==DebugAction::StepOver&&
                (point.callDepth<stepOrigin_.callDepth||
                 (point.callDepth==stepOrigin_.callDepth&&point.functionId==stepOrigin_.functionId&&
                    (point.location.filename!=stepOrigin_.location.filename||
                     point.location.line!=stepOrigin_.location.line||point.instructionIndex<=stepOrigin_.instructionIndex)));
            const bool shallStepOut=stepMode_==DebugAction::StepOut&&point.callDepth<stepOrigin_.callDepth;
            if(shallStepInto||shallStepOver||shallStepOut){stepMode_=DebugAction::Continue;return true;}
        }
        auto sourceFile=normalizedFiles_.find(point.location.filename);
        if(sourceFile==normalizedFiles_.end())
            sourceFile=normalizedFiles_.emplace(point.location.filename,normalizeFile(point.location.filename)).first;
        const auto& file=sourceFile->second;
        const bool sameStopLine=hasLastBreakpointPoint_&&
            lastBreakpointFile_==file&&
            lastBreakpointPoint_.location.line==point.location.line&&
            lastBreakpointPoint_.functionId==point.functionId&&
            point.instructionIndex>lastBreakpointPoint_.instructionIndex;
        // Keep the resume guard while execution is inside callees. A call
        // expression can emit more than one instruction on the same source
        // line, with other function locations in between; clearing the guard
        // there would make `continue` stop repeatedly on that one line.
        if(hasLastBreakpointPoint_&&
           lastBreakpointFile_==file&&
           lastBreakpointPoint_.functionId==point.functionId&&
           (lastBreakpointPoint_.location.line!=point.location.line||
            point.instructionIndex<=lastBreakpointPoint_.instructionIndex))
            hasLastBreakpointPoint_=false;
        if(!sameStopLine)for(std::size_t i=0;i<breakpoints_.size();++i)
        {
            auto& breakpoint=breakpoints_[i];
            if(!breakpoint.enabled||breakpoint.line!=point.location.line||breakpoint.file!=file)continue;
            ++breakpoint.hitCount;
            if(breakpoint.hitCount<=breakpoint.ignoreCount)continue;
            if(breakpoint.condition.empty())lineBreakpoint=true;
            else conditions.emplace_back(i,breakpoint.condition);
        }
        if(lineBreakpoint||!conditions.empty())
        {lastBreakpointPoint_=point;lastBreakpointFile_=file;hasLastBreakpointPoint_=true;}
        pendingBreakpointPause_=lineBreakpoint;
        pendingBreakpointFile_=lineBreakpoint?file:std::string{};
    }
    if(requested||lineBreakpoint)return true;
    for(const auto& [index,expression]:conditions)
    {
        bool matches=false;
        try{matches=evaluateCondition(expression);}catch(...){matches=false;}
        if(matches)
        {
            std::lock_guard lock(mutex_);pendingBreakpointPause_=true;
            auto sourceFile=normalizedFiles_.find(point.location.filename);
            if(sourceFile==normalizedFiles_.end())
                sourceFile=normalizedFiles_.emplace(point.location.filename,normalizeFile(point.location.filename)).first;
            pendingBreakpointFile_=sourceFile->second;return true;
        }
        static_cast<void>(index);
    }
    return false;
}

DebugAction DebuggerController::pause(const DebugSnapshot& snapshot,const DebugExecutionPoint& point)
{
    PauseHandler handler;
    {
        std::lock_guard lock(mutex_);
        snapshot_=snapshot;state_=DebuggerState::Paused;resumeReady_=false;handler=pauseHandler_;
        if(pendingBreakpointPause_)
        {lastBreakpointPoint_=point;lastBreakpointFile_=pendingBreakpointFile_;hasLastBreakpointPoint_=true;}
        pendingBreakpointPause_=false;
        condition_.notify_all();
    }
    DebugAction action=DebugAction::Stop;
    if(handler)action=handler(snapshot);
    else
    {
        std::unique_lock lock(mutex_);
        condition_.wait(lock,[this]{return resumeReady_;});
        action=resumedAction_;
    }
    {
        std::lock_guard lock(mutex_);
        if(action==DebugAction::Restart){restartRequested_=true;state_=DebuggerState::Ready;stepMode_=DebugAction::Continue;}
        else if(action==DebugAction::Stop){state_=DebuggerState::Stopped;stepMode_=DebugAction::Continue;}
        else
        {
            state_=DebuggerState::Running;stepMode_=action;stepOrigin_=point;stepAfterTick_=instructionTick_+1;
        }
        instructionChecksEnabled_.store(action!=DebugAction::Continue||!breakpoints_.empty(),std::memory_order_release);
        condition_.notify_all();
    }
    return action;
}

void DebuggerController::setState(const DebuggerState state)
{ std::lock_guard lock(mutex_);state_=state;condition_.notify_all(); }
} // namespace wobble

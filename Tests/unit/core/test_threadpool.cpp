/*
 * If not stated otherwise in this file or this component's LICENSE file the
 * following copyright and licenses apply:
 *
 * Copyright 2020 Metrological
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <atomic>
#include <chrono>
#include <functional>
#include <thread>

#include <gtest/gtest.h>

#ifndef MODULE_NAME
#include "../Module.h"
#endif

#include <core/core.h>

namespace Thunder {
namespace Tests {
namespace Core {

    static constexpr uint32_t MaxJobWaitTime = 1000; // In milliseconds
    static constexpr uint8_t MaxAdditionalWorker = 5;

    class EventControl {
    public:
        EventControl(const EventControl&) = delete;
        EventControl& operator=(const EventControl&) = delete;
        EventControl()
            : _event(false, true)
        {
        }
        ~EventControl() = default;

    public:
        void Notify()
        {
            _event.SetEvent();
        }
        uint32_t WaitForEvent(uint32_t waitTime)
        {
            return _event.Lock(waitTime);
        }
        void Reset()
        {
            _event.ResetEvent();
        }

    private:
        ::Thunder::Core::Event _event;
    };

    template<typename IMPLEMENTATION>
    class TestJob : public ::Thunder::Core::IDispatch, public EventControl {
    public:
        enum Status {
             INITIATED,
             CANCELED,
             COMPLETED,
        };

        TestJob() = delete;
        TestJob(const TestJob& copy) = delete;
        TestJob& operator=(const TestJob& RHS) = delete;
        ~TestJob() override = default;
        TestJob(IMPLEMENTATION& parent, const Status status, const uint32_t waitTime = 0, const bool checkParentState = false)
            : _parent(parent)
            , _status(status)
            , _waitTime(waitTime)
            , _checkParentState(checkParentState)
        {
        }

    public:
        Status GetStatus()
        {
            return _status;
        }
        void Cancelled()
        {
            _status = (_status != COMPLETED) ? CANCELED : _status;
        }
        void Dispatch() override
        {
            _status = COMPLETED;
            usleep(_waitTime);
            Notify();
            if (_checkParentState) {
                _parent.WaitForReady(this, _waitTime * 10);
            }
        }

    private:
        IMPLEMENTATION& _parent;
        Status _status;
        uint32_t _waitTime;
        bool _checkParentState;
    };


    template<typename IMPLEMENTATION>
    class JobControl {
    private:
        typedef std::map<::Thunder::Core::IDispatch*, EventControl*> JobMap;
    private:
        template<typename PARENTIMPL = IMPLEMENTATION>
        class ExternalWorker : public ::Thunder::Core::Thread {
        public:
            ExternalWorker() = delete;
            ExternalWorker& operator=(const ExternalWorker&) = delete;
            ExternalWorker(const ExternalWorker& copy)
                : _job(copy._job)
                , _parent(copy._parent)
                , _waitTime(copy._waitTime)
            {
            }

            ExternalWorker(PARENTIMPL &parent, ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job, const uint32_t waitTime = 0)
                : _job(job)
                , _parent(parent)
                , _waitTime(waitTime)
            {

                ::Thunder::Core::Thread::Run();
            }
            ~ExternalWorker()
            {
                Stop();
            }

        public:
            void Stop()
            {
                ::Thunder::Core::Thread::Stop();
                ::Thunder::Core::Thread::Wait(::Thunder::Core::Thread::STOPPED|::Thunder::Core::Thread::BLOCKED, ::Thunder::Core::infinite);
            }
            virtual uint32_t Worker() override
            {
                if (IsRunning()) {
                    _parent.Submit(_job, _waitTime);
                }
                ::Thunder::Core::Thread::Block();
                return (::Thunder::Core::infinite);
            }
        private:
            ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> _job;
            IMPLEMENTATION& _parent;
            uint32_t _waitTime;
        };

    public:
        JobControl() = delete;
        JobControl(const JobControl&) = delete;
        JobControl& operator=(const JobControl&) = delete;
        JobControl(IMPLEMENTATION &parent)
            : _index(0)
            , _parent(parent)
            , _external()
        {
        }
        ~JobControl() = default;

    public:
        void Stop()
        {
            for (auto& job: _jobs) {
                delete job.second;
            }
            _jobs.clear();
            for (auto& external: _external) {
                delete external;
            }
            _external.clear();
            ::Thunder::Core::Singleton::Dispose();
        }
        uint32_t WaitForReady(::Thunder::Core::IDispatch* job, const uint32_t waitTime = 0)
        {
            uint32_t result = ::Thunder::Core::ERROR_NONE;
            JobMap::iterator index = _jobs.find(job);
            if (index != _jobs.end()) {
                result = index->second->WaitForEvent(waitTime);
            }
            return result;
        }
        void NotifyReady(const ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>& job)
        {
            JobMap::iterator index = _jobs.find(job.operator->());
            if (index != _jobs.end()) {
                index->second->Notify();
            }
        }
        void SubmitUsingSelfWorker(::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>& job, const uint32_t waitTime = 0)
        {
            _jobs.emplace(std::piecewise_construct, std::forward_as_tuple(job.operator->()), std::forward_as_tuple(new EventControl()));

            _parent.Submit(job, waitTime);
        }
        void SubmitUsingExternalWorker(::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>& job, const uint32_t waitTime = 0)
        {
            if (_external.size() < MaxAdditionalWorker) {
                _jobs.emplace(std::piecewise_construct, std::forward_as_tuple(job.operator->()), std::forward_as_tuple(new EventControl()));

                _external.push_back(new ExternalWorker<IMPLEMENTATION>(_parent, job, waitTime));
            }
        }

    private:
        uint8_t _index;
        JobMap _jobs;
        IMPLEMENTATION& _parent;
        std::vector<ExternalWorker<IMPLEMENTATION>*> _external;
    };

    class Scheduler : public ::Thunder::Core::ThreadPool::IScheduler {
    private:
        class Timer {
        public:
            Timer& operator=(const Timer& RHS) = delete;
            Timer()
                : _job()
                , _pool(nullptr)
            {
            }
            Timer(const Timer& copy)
                : _job(copy._job)
                , _pool(copy._pool)
            {
            }
            Timer(::Thunder::Core::ThreadPool* pool, const ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>& job)
                : _job(job)
                , _pool(pool)
            {
            }
            ~Timer()
            {
            }

        public:
            uint64_t Timed(const uint64_t /* scheduledTime */)
            {
                ASSERT(_pool != nullptr);
                _pool->Submit(_job, ::Thunder::Core::infinite);
                //_job.Release();
                // No need to reschedule, just drop it..
                return (0);
            }

         private:
            ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> _job;
            ::Thunder::Core::ThreadPool* _pool;
        };
    public:
        Scheduler() = delete;
        Scheduler(const Scheduler&) = delete;
        Scheduler& operator=(const Scheduler&) = delete;

        Scheduler(::Thunder::Core::ThreadPool& pool)
            : _pool(pool)
            , _timer(1024 * 1024, _T("ThreadPool::Timer"))
        {
        }
        ~Scheduler() override = default;

    public:
        void Schedule(const ::Thunder::Core::Time& time, const ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>& job) override
        {
            _timer.Schedule(time, Timer(&_pool, job));
        }

    private:
        ::Thunder::Core::ThreadPool& _pool;
        ::Thunder::Core::TimerType<Timer> _timer;
    };

    class Dispatcher : public ::Thunder::Core::ThreadPool::IDispatcher {
    public:
        Dispatcher(const Dispatcher&) = delete;
        Dispatcher& operator=(const Dispatcher&) = delete;

        Dispatcher() = default;
        ~Dispatcher() override = default;

    private:
        void Initialize() override {
        }
        void Deinitialize() override {
        }
        void Dispatch(::Thunder::Core::IDispatch* job) override {
            job->Dispatch();
        }
    };

    class ThreadPoolTester : public EventControl, public JobControl<ThreadPoolTester> {
    private:
    public:
        ThreadPoolTester() = delete;
        ThreadPoolTester(const ThreadPoolTester&) = delete;
        ThreadPoolTester& operator=(const ThreadPoolTester&) = delete;
        ThreadPoolTester(const uint8_t count, const uint32_t stackSize, const uint32_t queueSize)
            : JobControl(*this)            
            , _queueSize(queueSize)
            , _dispatcher()
            , _pool(count, stackSize, queueSize, &_dispatcher, &_scheduler, nullptr, nullptr, (count > 2 ? (count - 1) : 1), (count > 2 ? (count - 1) : 1), 1)
            , _scheduler(_pool)
        {
        }
        ~ThreadPoolTester()
        {
            Stop();
        }

    public:
        uint32_t WaitForJobEvent(const ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>& job, const uint32_t waitTime = 0)
        {
            return static_cast<TestJob<ThreadPoolTester>&>(*job).WaitForEvent(waitTime);
        }
        bool QueueIsFull()
        {
            return (_pool.Pending() >= _queueSize);
        }
        bool QueueIsEmpty()
        {
             return (_pool.Pending() == 0);
        }
        void Stop()
        {
            _pool.Stop();
            assert(_pool.WaitForStop(5000) == true);
            JobControl<ThreadPoolTester>::Stop();
        }

        void Submit(const ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>& job, const uint32_t waitTime = 0)
        {
            _pool.Submit(job, waitTime);
        }

        ::Thunder::Core::ThreadPool& Pool() { return _pool; }
        const ::Thunder::Core::ThreadPool& Pool() const { return _pool; }

    private:
        uint32_t _queueSize;
        Dispatcher _dispatcher;
        ::Thunder::Core::ThreadPool _pool;
        Scheduler _scheduler;
    };

    class MinionTester : public ::Thunder::Core::Thread, public JobControl<MinionTester> {
    public:

        MinionTester() = delete;
        MinionTester(const MinionTester&) = delete;
        MinionTester& operator=(const MinionTester&) = delete;
        MinionTester(ThreadPoolTester& threadPool, const uint32_t queueSize)
            : JobControl(*this)
            , _queueSize(queueSize)
            , _threadPool(threadPool)
            , _dispatcher()
            , _minion(_threadPool.Pool(), &_dispatcher)
        {
        }
        ~MinionTester()
        {
            Shutdown();
        }

    public:
        void Submit(const ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>& job, const uint32_t waitTime = 0)
        {
            _threadPool.Pool().Submit(job, waitTime);
        }
        void RunThreadPool()
        {
            _threadPool.Pool().Run();
        }
        void Shutdown()
        {
            _threadPool.Stop();
            Stop();
        }
        void Revoke(const ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>& job, const uint32_t waitTime = 0)
        {
            _threadPool.Pool().Revoke(job, waitTime);
            Completed(job, waitTime);
        }
        uint32_t Completed(const ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>& job, const uint32_t waitTime)
        {
            uint32_t result = _minion.Completed(job, waitTime);

            TestJob<MinionTester>& testJob = static_cast<TestJob<MinionTester>&>(*job);
            const_cast<TestJob<MinionTester>&>(testJob).Cancelled();
            return result;
        }
        virtual uint32_t Worker() override
        {
            if (IsRunning()) {
                _minion.Process();
            }
            ::Thunder::Core::Thread::Block();
            return (::Thunder::Core::infinite);
        }
        void Stop()
        {
            ::Thunder::Core::Thread::Stop();
            ::Thunder::Core::Thread::Wait(::Thunder::Core::Thread::STOPPED|::Thunder::Core::Thread::BLOCKED, ::Thunder::Core::infinite);
            JobControl<MinionTester>::Stop();
        }
        uint32_t WaitForJobEvent(const ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>& job, const uint32_t waitTime = 0)
        {
            return static_cast<TestJob<MinionTester>&>(*job).WaitForEvent(waitTime);
        }
        bool QueueIsFull()
        {
            return (_threadPool.Pool().Pending() >= _queueSize);
        }
        bool QueueIsEmpty()
        {
             return (_threadPool.Pool().Pending() == 0);
        }
        
        ::Thunder::Core::ThreadPool::Minion& Minion() { return _minion; }
        const ::Thunder::Core::ThreadPool::Minion& Minion() const { return _minion; }

    private:
        uint32_t _queueSize;
        ThreadPoolTester& _threadPool;
        Dispatcher _dispatcher;
        ::Thunder::Core::ThreadPool::Minion _minion;
    };
    TEST(Core_ThreadPool, CheckMinion_ProcessJob)
    {
        uint8_t queueSize = 5;
        ThreadPoolTester threadPool(0, 0, queueSize);
        MinionTester minion(threadPool, queueSize);

        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job = ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<TestJob<MinionTester>>::Create(minion, TestJob<MinionTester>::INITIATED, 500));
        EXPECT_EQ(static_cast<TestJob<MinionTester>&>(*job).GetStatus(), TestJob<MinionTester>::INITIATED);
        minion.Submit(job);
        minion.Run();

        EXPECT_EQ(minion.WaitForJobEvent(job, MaxJobWaitTime * 2), ::Thunder::Core::ERROR_NONE);
        minion.NotifyReady(job);
        minion.Shutdown();
        EXPECT_EQ(static_cast<TestJob<MinionTester>&>(*job).GetStatus(), TestJob<MinionTester>::COMPLETED);

        ::Thunder::Core::ThreadPool::Metadata info;
        minion.Minion().Info(info);
        EXPECT_EQ(info.Runs, 1u);

        job.Release();
    }
    TEST(Core_ThreadPool, CheckMinion_ProcessJob_CheckActiveStateInBetweenDispatch)
    {
        uint8_t queueSize = 5;
        ThreadPoolTester threadPool(0, 0, queueSize);
        MinionTester minion(threadPool, queueSize);

        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job = ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<TestJob<MinionTester>>::Create(minion, TestJob<MinionTester>::INITIATED, 500, false));
        EXPECT_EQ(static_cast<TestJob<MinionTester>&>(*job).GetStatus(), TestJob<MinionTester>::INITIATED);
        EXPECT_EQ(minion.Minion().IsActive(), false);
        minion.SubmitUsingSelfWorker(job);
        EXPECT_EQ(minion.Minion().IsActive(), false);
        minion.Run();

        volatile bool queueIsEmpty = false;
        while((queueIsEmpty = minion.QueueIsEmpty()) != true) {
            __asm__ volatile("nop");
        }

        EXPECT_EQ(minion.Minion().IsActive(), true);

        EXPECT_EQ(minion.WaitForJobEvent(job, MaxJobWaitTime * 3), ::Thunder::Core::ERROR_NONE);
        minion.Shutdown();

        EXPECT_EQ(static_cast<TestJob<MinionTester>&>(*job).GetStatus(), TestJob<MinionTester>::COMPLETED);

        ::Thunder::Core::ThreadPool::Metadata info;
        minion.Minion().Info(info);
        EXPECT_EQ(info.Runs, 1u);

        job.Release();
    }
    TEST(Core_ThreadPool, CheckMinion_CancelJob_BeforeProcessing)
    {
        uint8_t queueSize = 5;
        ThreadPoolTester threadPool(0, 0, queueSize);
        MinionTester minion(threadPool, queueSize);

        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job = ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<TestJob<MinionTester>>::Create(minion, TestJob<MinionTester>::INITIATED));
        EXPECT_EQ(static_cast<TestJob<MinionTester>&>(*job).GetStatus(), TestJob<MinionTester>::INITIATED);
        EXPECT_EQ(minion.Minion().IsActive(), false);
        minion.Submit(job);
        EXPECT_EQ(minion.Minion().IsActive(), false);
        minion.Revoke(job);
        EXPECT_EQ(minion.Minion().IsActive(), false);
        EXPECT_EQ(static_cast<TestJob<MinionTester>&>(*job).GetStatus(), TestJob<MinionTester>::CANCELED);

        ::Thunder::Core::ThreadPool::Metadata info;
        minion.Minion().Info(info);
        EXPECT_EQ(info.Runs, 0u);

        job.Release();
    }
    TEST(Core_ThreadPool, CheckMinion_CancelJob_WhileProcessing)
    {
        uint8_t queueSize = 5;
        ThreadPoolTester threadPool(0, 0, queueSize);
        MinionTester minion(threadPool, queueSize);

        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job = ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<TestJob<MinionTester>>::Create(minion, TestJob<MinionTester>::INITIATED, 500));
        EXPECT_EQ(static_cast<TestJob<MinionTester>&>(*job).GetStatus(), TestJob<MinionTester>::INITIATED);
        EXPECT_EQ(minion.Minion().IsActive(), false);
        minion.Submit(job);
        EXPECT_EQ(minion.Minion().IsActive(), false);
        minion.Run();

        volatile bool queueIsEmpty = false;
        while((queueIsEmpty = minion.QueueIsEmpty()) != true) {
            __asm__ volatile("nop");
        }
        minion.Revoke(job);
        EXPECT_EQ(minion.WaitForJobEvent(job, MaxJobWaitTime * 3), ::Thunder::Core::ERROR_NONE);
        minion.Shutdown();
        EXPECT_EQ(minion.Minion().IsActive(), false);
        EXPECT_EQ(static_cast<TestJob<MinionTester>&>(*job).GetStatus(), TestJob<MinionTester>::COMPLETED);

        ::Thunder::Core::ThreadPool::Metadata info;
        minion.Minion().Info(info);
        EXPECT_EQ(info.Runs, 1u);

        job.Release();
    }
    TEST(Core_ThreadPool, CheckMinion_CancelJob_WhileProcessing_ByAddingWaitOnTheDispatcher)
    {
        uint8_t queueSize = 5;
        ThreadPoolTester threadPool(0, 0, queueSize);
        MinionTester minion(threadPool, queueSize);
        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job = ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<TestJob<MinionTester>>::Create(minion, TestJob<MinionTester>::INITIATED, 500, false));
        EXPECT_EQ(static_cast<TestJob<MinionTester>&>(*job).GetStatus(), TestJob<MinionTester>::INITIATED);
        EXPECT_EQ(minion.Minion().IsActive(), false);
        minion.SubmitUsingSelfWorker(job);
        EXPECT_EQ(minion.Minion().IsActive(), false);
        minion.Run();

        volatile bool queueIsEmpty = false;
        while((queueIsEmpty = minion.QueueIsEmpty()) != true) {
            __asm__ volatile("nop");
        }

        EXPECT_EQ(minion.Minion().IsActive(), true);

        minion.Revoke(job);
        EXPECT_EQ(minion.Minion().IsActive(), true);

        EXPECT_EQ(minion.WaitForJobEvent(job, MaxJobWaitTime * 3), ::Thunder::Core::ERROR_NONE);
        EXPECT_EQ(static_cast<TestJob<MinionTester>&>(*job).GetStatus(), TestJob<MinionTester>::COMPLETED);

        ::Thunder::Core::ThreadPool::Metadata info;
        minion.Minion().Info(info);
        EXPECT_EQ(info.Runs, 1u);

        minion.Shutdown();
        EXPECT_EQ(minion.Minion().IsActive(), false);
        job.Release();
    }
    TEST(Core_ThreadPool, CheckMinion_ProcessMultipleJobs)
    {
        uint8_t queueSize = 5;
        uint8_t additionalJobs = 1;
        ThreadPoolTester threadPool(0, 0, queueSize);
        MinionTester minion(threadPool, queueSize);
        std::vector<::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>> jobs;
        for (uint16_t i = 0; i < static_cast<uint16_t>(queueSize + additionalJobs); ++i) {
            jobs.push_back(::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<TestJob<MinionTester>>::Create(minion, TestJob<MinionTester>::INITIATED, 500)));
        }
        for (auto& job: jobs) {
            EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*job).GetStatus(), TestJob<ThreadPoolTester>::INITIATED);
            if (minion.QueueIsFull() == false) {
                minion.SubmitUsingSelfWorker(job);
            } else {
                EXPECT_EQ(minion.QueueIsFull(), true);
                minion.SubmitUsingExternalWorker(job, ::Thunder::Core::infinite);
            }
        }
        EXPECT_EQ(minion.QueueIsFull(), true);
        EXPECT_EQ(minion.QueueIsEmpty(), false);

        minion.Run();
        for (auto& job: jobs) {
            EXPECT_EQ(minion.WaitForJobEvent(job, MaxJobWaitTime), ::Thunder::Core::ERROR_NONE);
        }

        minion.Shutdown();

        for (auto& job: jobs) {
            EXPECT_EQ(static_cast<TestJob<MinionTester>&>(*job).GetStatus(), TestJob<MinionTester>::COMPLETED);
        }

        ::Thunder::Core::ThreadPool::Metadata info;
        minion.Minion().Info(info);
        EXPECT_EQ(info.Runs, 6u);

        for (auto& job: jobs) {
            job.Release();
        }
        jobs.clear();
    }
    TEST(Core_ThreadPool, CheckMinion_ProcessMultipleJobs_CancelInBetween)
    {
        uint8_t queueSize = 5;
        uint8_t additionalJobs = 2;
        ThreadPoolTester threadPool(0, 0, queueSize);
        MinionTester minion(threadPool, queueSize);
        std::vector<::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>> jobs;
        for (uint16_t i = 0; i < static_cast<uint16_t>(queueSize + additionalJobs); ++i) {
            jobs.push_back(::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<TestJob<MinionTester>>::Create(minion, TestJob<MinionTester>::INITIATED, 500)));
        }

        for (auto& job: jobs) {
            EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*job).GetStatus(), TestJob<ThreadPoolTester>::INITIATED);
            if (minion.QueueIsFull() == false) {
                minion.SubmitUsingSelfWorker(job);
            } else {
                EXPECT_EQ(minion.QueueIsFull(), true);
                minion.SubmitUsingExternalWorker(job, ::Thunder::Core::infinite);
            }
        }
        EXPECT_EQ(minion.QueueIsFull(), true);
        EXPECT_EQ(minion.QueueIsEmpty(), false);

        minion.Revoke(jobs[3]);
        minion.Revoke(jobs[4]);

        minion.Run();
        for (size_t i = 0; i < jobs.size(); ++i) {
            if ((i == 3) || (i == 4)) {
                EXPECT_EQ(minion.WaitForJobEvent(jobs[i], MaxJobWaitTime), ::Thunder::Core::ERROR_TIMEDOUT);
            } else {
                EXPECT_EQ(minion.WaitForJobEvent(jobs[i], MaxJobWaitTime), ::Thunder::Core::ERROR_NONE);
            }
        }

        for (size_t i = 0; i < jobs.size(); ++i) {
            if ((i == 3) || (i == 4)) {
                EXPECT_EQ(static_cast<TestJob<MinionTester>&>(*jobs[i]).GetStatus(), TestJob<MinionTester>::CANCELED);
            } else {
                EXPECT_EQ(static_cast<TestJob<MinionTester>&>(*jobs[i]).GetStatus(), TestJob<MinionTester>::COMPLETED);
            }
        }

        minion.Shutdown();

        ::Thunder::Core::ThreadPool::Metadata info;
        minion.Minion().Info(info);
        EXPECT_EQ(info.Runs, queueSize);

        for (auto& job: jobs) {
            job.Release();
        }
        jobs.clear();
    }

    TEST(Core_ThreadPool, CheckThreadPool_ProcessJob)
    {
        uint32_t queueSize = 1;
        uint32_t threadCount = 1;
        ThreadPoolTester threadPool(threadCount, 0, queueSize);
        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job = ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<TestJob<ThreadPoolTester>>::Create(threadPool, TestJob<ThreadPoolTester>::INITIATED, 500));
        EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*job).GetStatus(), TestJob<ThreadPoolTester>::INITIATED);
        threadPool.Pool().Submit(job, 0);
        EXPECT_EQ(threadPool.Pool().Pending(), queueSize);
        EXPECT_EQ(threadPool.QueueIsEmpty(), false);
        threadPool.Pool().Run();
        while(threadPool.QueueIsEmpty() != true) {
            __asm__ volatile("nop");
        }
        EXPECT_EQ(threadPool.WaitForJobEvent(job, MaxJobWaitTime), ::Thunder::Core::ERROR_NONE);
        EXPECT_EQ(threadPool.Pool().Pending(), 0u);
        threadPool.Stop();

        EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*job).GetStatus(), TestJob<ThreadPoolTester>::COMPLETED);
        job.Release();
    }

    TEST(Core_ThreadPool, CheckThreadPool_RevokeJob)
    {
        uint32_t queueSize = 1;
        uint32_t threadCount = 1;
        ThreadPoolTester threadPool(threadCount, 0, queueSize);

        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job = ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<TestJob<ThreadPoolTester>>::Create(threadPool, TestJob<ThreadPoolTester>::INITIATED));
        EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*job).GetStatus(), TestJob<ThreadPoolTester>::INITIATED);
        threadPool.Pool().Submit(job, 0);
        EXPECT_EQ(threadPool.Pool().Pending(), queueSize);
        threadPool.Pool().Revoke(job, 0);
        EXPECT_EQ(threadPool.Pool().Pending(), 0u);
        EXPECT_EQ(threadPool.QueueIsEmpty(), true);
        threadPool.Pool().Run();
        threadPool.Stop();

        EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*job).GetStatus(), TestJob<ThreadPoolTester>::INITIATED);
        job.Release();
    }
    TEST(Core_ThreadPool, DISABLED_CheckThreadPool_CancelJob_WhileProcessing)
    {
        uint32_t queueSize = 1;
        uint32_t threadCount = 1;
        ThreadPoolTester threadPool(threadCount, 0, queueSize);

        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job = ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<TestJob<ThreadPoolTester>>::Create(threadPool, TestJob<ThreadPoolTester>::INITIATED, 1000));
        EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*job).GetStatus(), TestJob<ThreadPoolTester>::INITIATED);
        threadPool.Pool().Submit(job, 0);
        EXPECT_EQ(threadPool.Pool().Pending(), queueSize);
        EXPECT_EQ(threadPool.QueueIsEmpty(), false);
        threadPool.Pool().Run();
        EXPECT_EQ(threadPool.QueueIsEmpty(), false);
        while(threadPool.QueueIsEmpty() != true) {
            __asm__ volatile("nop");
        }
        threadPool.Pool().Revoke(job, 0);
        EXPECT_EQ(threadPool.Pool().Pending(), 0u);
        EXPECT_EQ(threadPool.WaitForJobEvent(job, MaxJobWaitTime * 3), ::Thunder::Core::ERROR_NONE);
        threadPool.Stop();

        EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*job).GetStatus(), TestJob<ThreadPoolTester>::COMPLETED);
        job.Release();
    }
    void CheckThreadPool_ProcessMultipleJobs(const uint8_t threadCount, const uint8_t queueSize, const uint8_t additionalJobs)
    {
        ThreadPoolTester threadPool(threadCount, 0, queueSize);

        std::vector<::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>> jobs;
        // Create Jobs with more than Queue size. i.e, queueSize + additionalJobs
        for (uint16_t i = 0; i < static_cast<uint16_t>(queueSize + additionalJobs); ++i) {
            jobs.push_back(::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<TestJob<ThreadPoolTester>>::Create(threadPool, TestJob<ThreadPoolTester>::INITIATED, 500)));
        }

        for (auto& job: jobs) {
            EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*job).GetStatus(), TestJob<ThreadPoolTester>::INITIATED);
            if (threadPool.QueueIsFull() == false) {
                threadPool.SubmitUsingSelfWorker(job);
            } else {
                EXPECT_EQ(threadPool.QueueIsFull(), true);
                threadPool.SubmitUsingExternalWorker(job, ::Thunder::Core::infinite);
                
            }
        }
        usleep(1000);

        EXPECT_EQ(threadPool.QueueIsFull(), true);
        EXPECT_EQ(threadPool.QueueIsEmpty(), false);
        EXPECT_GE(threadPool.Pool().Pending(), queueSize);

        threadPool.Pool().Run();
        for (auto& job: jobs) {
            EXPECT_EQ(threadPool.WaitForJobEvent(job, MaxJobWaitTime * 3), ::Thunder::Core::ERROR_NONE);
        }

        for (auto& job: jobs) {
            EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*job).GetStatus(), TestJob<ThreadPoolTester>::COMPLETED);
        }

        uint8_t totalRuns = 0;

        ::Thunder::Core::ThreadPool::Metadata* info = new ::Thunder::Core::ThreadPool::Metadata[threadCount];
        std::vector<string> jobsStrings;

        threadPool.Pool().Snapshot(threadCount, info, jobsStrings);

        for (uint8_t i = 0; i < threadCount; ++i) {
            totalRuns += info[i].Runs;
        }

        delete[] info;

        EXPECT_EQ(totalRuns, static_cast<uint32_t>(queueSize + additionalJobs));

        threadPool.Stop();

        for (auto& job: jobs) {
            job.Release();
        }
        jobs.clear();
    }
    TEST(Core_ThreadPool, CheckThreadPool_ProcessMultipleJobs)
    {
        CheckThreadPool_ProcessMultipleJobs(5, 1, 0);
        CheckThreadPool_ProcessMultipleJobs(5, 5, 0);
    }
    TEST(Core_ThreadPool, CheckThreadPool_ProcessMultipleJobs_AdditionalJobs)
    {
        //CheckThreadPool_ProcessMultipleJobs(5, 1, 1);
        CheckThreadPool_ProcessMultipleJobs(5, 5, 5);
    }

    TEST(Core_ThreadPool, CheckThreadPool_ProcessMultipleJobs_CancelInBetween)
    {
        uint8_t queueSize = 5;
        uint8_t additionalJobs = 2;
        uint8_t threadCount = 1;
        ThreadPoolTester threadPool(threadCount, 0, queueSize);
        EXPECT_EQ(threadPool.Pool().Count(), threadCount);

        std::vector<::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>> jobs;
        // Create Jobs with more than Queue size. i.e, queueSize + additionalJobs
        for (uint16_t i = 0; i < static_cast<uint16_t>(queueSize + additionalJobs); ++i) {
            jobs.push_back(::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<TestJob<ThreadPoolTester>>::Create(threadPool, TestJob<ThreadPoolTester>::INITIATED, 500)));
        }

        for (auto& job: jobs) {
            EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*job).GetStatus(), TestJob<ThreadPoolTester>::INITIATED);
            if (threadPool.QueueIsFull() == false) {
                threadPool.SubmitUsingSelfWorker(job);
            } else {
                EXPECT_EQ(threadPool.QueueIsFull(), true);
                threadPool.SubmitUsingExternalWorker(job, ::Thunder::Core::infinite);
            }
        }
        EXPECT_EQ(threadPool.QueueIsFull(), true);
        EXPECT_EQ(threadPool.QueueIsEmpty(), false);
        EXPECT_GE(threadPool.Pool().Pending(), queueSize);

        threadPool.Pool().Run();
        threadPool.Pool().Revoke(jobs[3], 0);
        threadPool.Pool().Revoke(jobs[4], 0);

        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> newJob = ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<TestJob<ThreadPoolTester>>::Create(threadPool, TestJob<ThreadPoolTester>::INITIATED));
        EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*newJob).GetStatus(), TestJob<ThreadPoolTester>::INITIATED);
        // Try to push additional job to queue from external worker
        threadPool.SubmitUsingSelfWorker(newJob, MaxJobWaitTime);
        jobs.push_back(newJob);

        for (size_t i = 0; i < jobs.size(); ++i) {
            if ((i == 3) || (i == 4)) {
                EXPECT_EQ(threadPool.WaitForJobEvent(jobs[i], MaxJobWaitTime), ::Thunder::Core::ERROR_TIMEDOUT);
            } else {
                EXPECT_EQ(threadPool.WaitForJobEvent(jobs[i], MaxJobWaitTime * 2), ::Thunder::Core::ERROR_NONE);
            }
        }
        for (size_t i = 0; i < jobs.size(); ++i) {
            if ((i == 3) || (i == 4)) {
                EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*jobs[i]).GetStatus(), TestJob<ThreadPoolTester>::INITIATED);
            } else {
                EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*jobs[i]).GetStatus(), TestJob<ThreadPoolTester>::COMPLETED);
            }
        }

        uint8_t totalRuns = 0;

        ::Thunder::Core::ThreadPool::Metadata* info = new ::Thunder::Core::ThreadPool::Metadata[threadCount];
        std::vector<string> jobsStrings;

        threadPool.Pool().Snapshot(threadCount, info, jobsStrings);

        for (uint8_t i = 0; i < threadCount; ++i) {
            totalRuns += info[i].Runs;
        }
        delete[] info;

        EXPECT_EQ(totalRuns, queueSize + additionalJobs - 1);

        threadPool.Stop();

        for (auto& job: jobs) {
            job.Release();
        }
        jobs.clear();
    }
    void CheckThreadPool_ProcessMultipleJobs_CancelInBetween_WithMultiplePool(const uint8_t threadCount, const uint8_t queueSize, const uint8_t additionalJobs)
    {
        ThreadPoolTester threadPool(threadCount, 0, queueSize);
        EXPECT_EQ(threadPool.Pool().Count(), threadCount);

        std::vector<::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>> jobs;
        // Create Jobs with more than Queue size. i.e, queueSize + additionalJobs
        for (uint16_t i = 0; i < static_cast<uint16_t>(queueSize + additionalJobs); ++i) {
            jobs.push_back(::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<TestJob<ThreadPoolTester>>::Create(threadPool, TestJob<ThreadPoolTester>::INITIATED, 500, false)));
        }

        for (auto& job: jobs) {
            EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*job).GetStatus(), TestJob<ThreadPoolTester>::INITIATED);
            if (threadPool.QueueIsFull() == false) {
                threadPool.SubmitUsingSelfWorker(job);
            } else {
                EXPECT_EQ(threadPool.QueueIsFull(), true);
                threadPool.SubmitUsingExternalWorker(job, ::Thunder::Core::infinite);
            }
        }
        EXPECT_EQ(threadPool.QueueIsEmpty(), false);
        EXPECT_GE(threadPool.Pool().Pending(), queueSize);

        threadPool.Pool().Run();
        usleep(100);

        for (size_t i = 0; i < jobs.size(); ++i) {
            EXPECT_EQ(threadPool.WaitForJobEvent(jobs[i], MaxJobWaitTime * 5), ::Thunder::Core::ERROR_NONE);
            if ((i == 3) || (i == 4)) {
                threadPool.Pool().Revoke(jobs[i], 0);
            }
        }

        for (auto& job: jobs) {
            EXPECT_EQ(static_cast<TestJob<ThreadPoolTester>&>(*job).GetStatus(), TestJob<ThreadPoolTester>::COMPLETED);
        }

        uint8_t totalRuns = 0;

        ::Thunder::Core::ThreadPool::Metadata* info = new ::Thunder::Core::ThreadPool::Metadata[threadCount];
        std::vector<string> jobsStrings;

        threadPool.Pool().Snapshot(threadCount, info, jobsStrings);

        for (uint8_t i = 0; i < threadCount; ++i) {
            totalRuns += info[i].Runs;
        }

        delete[] info;

        EXPECT_EQ(totalRuns, queueSize + additionalJobs);

        threadPool.Stop();

        for (auto& job: jobs) {
            job.Release();
        }
        jobs.clear();
    }
    TEST(Core_ThreadPool, CheckThreadPool_ProcessMultipleJobs_CancelInBetween_WithSinglePool)
    {
        CheckThreadPool_ProcessMultipleJobs_CancelInBetween_WithMultiplePool(1, 5, 0);
    }
    TEST(Core_ThreadPool, CheckThreadPool_ProcessMultipleJobs_CancelInBetween_WithSinglePool_AdditionalJob)
    {
        CheckThreadPool_ProcessMultipleJobs_CancelInBetween_WithMultiplePool(1, 5, 1);
        CheckThreadPool_ProcessMultipleJobs_CancelInBetween_WithMultiplePool(1, 5, 5);
    }
    TEST(Core_ThreadPool, CheckThreadPool_ProcessMultipleJobs_CancelInBetween_WithMultiplePool)
    {
        CheckThreadPool_ProcessMultipleJobs_CancelInBetween_WithMultiplePool(5, 5, 0);
    }
    TEST(Core_ThreadPool, CheckThreadPool_ProcessMultipleJobs_CancelInBetween_WithMultiplePool_AdditionalJob)
    {
        CheckThreadPool_ProcessMultipleJobs_CancelInBetween_WithMultiplePool(5, 5, 1);
        CheckThreadPool_ProcessMultipleJobs_CancelInBetween_WithMultiplePool(5, 5, 5);
    }
    class ThreadJobTester : public EventControl {
    public:
        ThreadJobTester(const ThreadJobTester&) = delete;
        ThreadJobTester& operator=(const ThreadJobTester&) = delete;

        ThreadJobTester()
            : _expectedTime()
            , _job(*this)
        {
        }
        ~ThreadJobTester() = default;

        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> Submit()
        {
            return _job.Submit();
        }
        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> Reschedule(const ::Thunder::Core::Time& time)
        {
            return _job.Reschedule(time);
        }
        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> Revoke()
        {
            ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job = _job.Revoke();
            _job.Revoked();
            return job;
        }
        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> Idle()
        {
            return _job.Idle();
        }
        bool IsIdle()
        {
            return _job.IsIdle();
        }
        bool WaitUntilIdle(const uint32_t waitTime)
        {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(waitTime);

            while ((IsIdle() == false) && (std::chrono::steady_clock::now() < deadline)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }

            return IsIdle();
        }

    public:
        void Dispatch()
        {
            Notify();
        }

    private:
        ::Thunder::Core::Time _expectedTime;
        ::Thunder::Core::ThreadPool::JobType<ThreadJobTester&> _job;
    };

    void CheckThreadPool_JobType_Submit_Using_Idle(const uint8_t threadCount, const uint8_t queueSize, const uint8_t additionalJobs, const uint8_t cancelJobsCount, const uint8_t* cancelJobsId)
    {
        ThreadPoolTester threadPool(threadCount, 0, queueSize);
        EXPECT_EQ(threadPool.Pool().Count(), threadCount);

        std::vector<::Thunder::Core::ProxyType<ThreadJobTester>> jobs;
        // Create Jobs with more than Queue size. i.e, queueSize + additionalJobs
        for (uint16_t i = 0; i < static_cast<uint16_t>(queueSize + additionalJobs); ++i) {
            jobs.push_back(::Thunder::Core::ProxyType<ThreadJobTester>(::Thunder::Core::ProxyType<ThreadJobTester>::Create()));
        }

        for (size_t i = 0; i < jobs.size(); ++i) {
            bool isCanceledJob = false;
            for (uint8_t cancelIndex = 0; cancelIndex < cancelJobsCount; cancelIndex++)
            {
                if (i == cancelJobsId[cancelIndex]) {
                    isCanceledJob = true;
                    break;
                }
            }
            ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job;
            if (isCanceledJob == true) {
                EXPECT_EQ(jobs[i]->IsIdle(), true);
                job = (jobs[i]->Idle());
                EXPECT_EQ(jobs[i]->IsIdle(), false);
                job = (jobs[i]->Revoke());
                EXPECT_EQ(jobs[i]->IsIdle(), true);

            } else {
                EXPECT_EQ(jobs[i]->IsIdle(), true);
                job = (jobs[i]->Idle());
                EXPECT_EQ(jobs[i]->IsIdle(), false);

                // Try to get same job again
                ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> jobRetry = (jobs[i]->Idle());
                EXPECT_EQ(jobRetry.IsValid(), false);
            }
            if (job.IsValid() && (jobs[i]->IsIdle() != true)) {
                if (threadPool.QueueIsFull() == false) {
                    threadPool.SubmitUsingSelfWorker(job);
                } else {
                    EXPECT_EQ(threadPool.QueueIsFull(), true);
                    threadPool.SubmitUsingExternalWorker(job, ::Thunder::Core::infinite);
                }
            }
        }
        EXPECT_EQ(threadPool.Pool().Pending(), static_cast<uint32_t>(queueSize - cancelJobsCount));

        threadPool.Pool().Run();
        usleep(100);

        for (size_t i = 0; i < jobs.size(); ++i) {
            bool isCanceledJob = false;
            for (uint8_t cancelIndex = 0; cancelIndex < cancelJobsCount; cancelIndex++)
            {
                if (i == cancelJobsId[cancelIndex]) {
                    isCanceledJob = true;
                    break;
                }
            }
            if (isCanceledJob == true) {
                EXPECT_EQ(jobs[i]->WaitForEvent(MaxJobWaitTime * 3), ::Thunder::Core::ERROR_TIMEDOUT);
            } else {
                EXPECT_EQ(jobs[i]->WaitForEvent(MaxJobWaitTime * 3), ::Thunder::Core::ERROR_NONE);
                usleep(500);
            }
            EXPECT_EQ(jobs[i]->IsIdle(), true);
        }

        uint8_t totalRuns = 0;

        ::Thunder::Core::ThreadPool::Metadata* info = new ::Thunder::Core::ThreadPool::Metadata[threadCount];
        std::vector<string> jobsStrings;

        threadPool.Pool().Snapshot(threadCount, info, jobsStrings);

        for (uint8_t i = 0; i < threadCount; ++i) {
            totalRuns += info[i].Runs;
        }

        delete[] info;

        EXPECT_EQ(totalRuns, queueSize + additionalJobs - cancelJobsCount);

        threadPool.Stop();

        for (auto& job: jobs) {
            job.Release();
        }
        jobs.clear();
    }

    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_SinglePool_SingleJob)
    {
        CheckThreadPool_JobType_Submit_Using_Idle(1, 1, 0, 0, nullptr);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_SinglePool_SingleJob_CancelJobs)
    {
        const uint8_t job = 0;
        CheckThreadPool_JobType_Submit_Using_Idle(1, 1, 0, 1, &job);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_SinglePool_MultipleJobs)
    {
        CheckThreadPool_JobType_Submit_Using_Idle(1, 5, 0, 0, nullptr);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_SinglePool_MultipleJobs_CancelJobs)
    {
        const uint8_t jobs[] = {0, 2};
        CheckThreadPool_JobType_Submit_Using_Idle(1, 5, 0, sizeof(jobs), jobs);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_MultiplePool_MultipleJobs)
    {
        CheckThreadPool_JobType_Submit_Using_Idle(5, 5, 0, 0, nullptr);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_MultiplePool_MultipleJobs_CancelJobs)
    {
        const uint8_t jobs[] = {0, 2};
        CheckThreadPool_JobType_Submit_Using_Idle(5, 5, 0, sizeof(jobs), jobs);
    }

    void CheckThreadPool_JobType_Submit_Using_Submit(const uint8_t threadCount, const uint8_t queueSize, const uint8_t additionalJobs, const uint8_t cancelJobsCount, const uint8_t* cancelJobsId)
    {
        ThreadPoolTester threadPool(threadCount, 0, queueSize);
        EXPECT_EQ(threadPool.Pool().Count(), threadCount);

        std::vector<::Thunder::Core::ProxyType<ThreadJobTester>> jobs;
        // Create Jobs with more than Queue size. i.e, queueSize + additionalJobs
        for (uint16_t i = 0; i < static_cast<uint16_t>(queueSize + additionalJobs); ++i) {
            jobs.push_back(::Thunder::Core::ProxyType<ThreadJobTester>(::Thunder::Core::ProxyType<ThreadJobTester>::Create()));
        }

        for (size_t i = 0; i < jobs.size(); ++i) {
            bool isCanceledJob = false;
            for (uint8_t cancelIndex = 0; cancelIndex < cancelJobsCount; cancelIndex++)
            {
                if (i == cancelJobsId[cancelIndex]) {
                    isCanceledJob = true;
                    break;
                }
            }
            ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job;
            if (isCanceledJob == true) {
                EXPECT_EQ(jobs[i]->IsIdle(), true);
                job = (jobs[i]->Idle());
                EXPECT_EQ(jobs[i]->IsIdle(), false);
                job = (jobs[i]->Revoke());
                EXPECT_EQ(jobs[i]->IsIdle(), true);
            } else {
                EXPECT_EQ(jobs[i]->IsIdle(), true);
                job = (jobs[i]->Submit());
                EXPECT_EQ(jobs[i]->IsIdle(), false);

                // Try to get same job again
                ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> jobRetry = (jobs[i]->Submit());
                EXPECT_EQ(jobRetry.IsValid(), false);
            }
            if (job.IsValid() && (jobs[i]->IsIdle() != true)) {
                if (threadPool.QueueIsFull() == false) {
                    threadPool.SubmitUsingSelfWorker(job);
                } else {
                    EXPECT_EQ(threadPool.QueueIsFull(), true);
                    threadPool.SubmitUsingExternalWorker(job, ::Thunder::Core::infinite);
                }
            }
        }
        EXPECT_EQ(threadPool.Pool().Pending(), static_cast<uint32_t>(queueSize - cancelJobsCount));

        threadPool.Pool().Run();
        usleep(100);

        for (size_t i = 0; i < jobs.size(); ++i) {
            bool isCanceledJob = false;
            for (uint8_t cancelIndex = 0; cancelIndex < cancelJobsCount; cancelIndex++)
            {
                if (i == cancelJobsId[cancelIndex]) {
                    isCanceledJob = true;
                    break;
                }
            }
            if (isCanceledJob == true) {
                EXPECT_EQ(jobs[i]->WaitForEvent(MaxJobWaitTime * 3), ::Thunder::Core::ERROR_TIMEDOUT);
            } else {
                EXPECT_EQ(jobs[i]->WaitForEvent(MaxJobWaitTime * 3), ::Thunder::Core::ERROR_NONE);
                usleep(100);
            }
            EXPECT_EQ(jobs[i]->IsIdle(), true);
        }

        uint8_t totalRuns = 0;

        ::Thunder::Core::ThreadPool::Metadata* info = new ::Thunder::Core::ThreadPool::Metadata[threadCount];
        std::vector<string> jobsStrings;

        threadPool.Pool().Snapshot(threadCount, info, jobsStrings);

        for (uint8_t i = 0; i < threadCount; ++i) {
            totalRuns += info[i].Runs;
        }

        delete[] info;

        EXPECT_EQ(totalRuns, queueSize + additionalJobs - cancelJobsCount);

        threadPool.Stop();

        for (auto& job: jobs) {
            job.Release();
        }
        jobs.clear();
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_Using_Submit_SinglePool_SingleJob)
    {
        CheckThreadPool_JobType_Submit_Using_Submit(1, 1, 0, 0, nullptr);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_Using_Submit_SinglePool_SingleJob_CancelJobs)
    {
        const uint8_t job = 0;
        CheckThreadPool_JobType_Submit_Using_Submit(1, 1, 0, 1, &job);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_Using_Submit_SinglePool_MultipleJobs)
    {
        CheckThreadPool_JobType_Submit_Using_Submit(1, 5, 0, 0, nullptr);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_Using_Submit_SinglePool_MultipleJobs_CancelJobs)
    {
        const uint8_t jobs[] = {0, 2};
        CheckThreadPool_JobType_Submit_Using_Submit(1, 5, 0, sizeof(jobs), jobs);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_Using_Submit_MultiplePool_MultipleJobs)
    {
        CheckThreadPool_JobType_Submit_Using_Submit(5, 5, 0, 0, nullptr);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_Using_Submit_MultiplePool_MultipleJobs_CancelJobs)
    {
        const uint8_t jobs[] = {0, 2};
        CheckThreadPool_JobType_Submit_Using_Submit(5, 5, 0, sizeof(jobs), jobs);
    }

    void CheckThreadPool_JobType_Submit_Using_Reschedule(const uint8_t threadCount, const uint8_t queueSize, const uint8_t additionalJobs, const uint8_t cancelJobsCount, const uint8_t* cancelJobsId, const uint16_t scheduledTimes[])
    {
        ThreadPoolTester threadPool(threadCount, 0, queueSize);
        EXPECT_EQ(threadPool.Pool().Count(), threadCount);
        threadPool.Pool().Run();

        std::vector<::Thunder::Core::ProxyType<ThreadJobTester>> jobs;
        // Create Jobs with more than Queue size. i.e, queueSize + additionalJobs
        for (uint16_t i = 0; i < static_cast<uint16_t>(queueSize + additionalJobs); ++i) {
            jobs.push_back(::Thunder::Core::ProxyType<ThreadJobTester>(::Thunder::Core::ProxyType<ThreadJobTester>::Create()));
        }
        for (size_t i = 0; i < jobs.size(); ++i) {
            bool isCanceledJob = false;
            for (uint8_t cancelIndex = 0; cancelIndex < cancelJobsCount; cancelIndex++)
            {
                if (i == cancelJobsId[cancelIndex]) {
                    isCanceledJob = true;
                    break;
                }
            }
            ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job;
            if (isCanceledJob == true) {
                EXPECT_EQ(jobs[i]->IsIdle(), true);
                job = (jobs[i]->Idle());
                EXPECT_EQ(jobs[i]->IsIdle(), false);
                job = (jobs[i]->Revoke());
                EXPECT_EQ(jobs[i]->IsIdle(), true);
            } else {
                EXPECT_EQ(jobs[i]->IsIdle(), true);
                job = (jobs[i]->Reschedule(::Thunder::Core::Time::Now().Add(scheduledTimes[i])));
                EXPECT_EQ(jobs[i]->IsIdle(), false);

                // Try to get same job again
                ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> jobRetry = (jobs[i]->Reschedule(::Thunder::Core::Time::Now().Add(scheduledTimes[i])));
                EXPECT_EQ(jobRetry.IsValid(), false);
            }
            if (job.IsValid() && (jobs[i]->IsIdle() != true)) {
                if (threadPool.QueueIsFull() == false) {
                    threadPool.SubmitUsingSelfWorker(job);
                } else {
                    threadPool.SubmitUsingExternalWorker(job, ::Thunder::Core::infinite);
                }
            }
        }

        for (size_t i = 0; i < jobs.size(); ++i) {
            bool isCanceledJob = false;
            for (uint8_t cancelIndex = 0; cancelIndex < cancelJobsCount; cancelIndex++)
            {
                if (i == cancelJobsId[cancelIndex]) {
                    isCanceledJob = true;
                    break;
                }
            }
            if (isCanceledJob == true) {
                EXPECT_EQ(jobs[i]->WaitForEvent(MaxJobWaitTime * 3), ::Thunder::Core::ERROR_TIMEDOUT);
                EXPECT_EQ(jobs[i]->IsIdle(), true);
            } else {
                EXPECT_EQ(jobs[i]->WaitForEvent(MaxJobWaitTime * 4), ::Thunder::Core::ERROR_NONE);
                EXPECT_TRUE(jobs[i]->WaitUntilIdle(MaxJobWaitTime));
            }
        }

        uint8_t totalRuns = 0;

        ::Thunder::Core::ThreadPool::Metadata* info = new ::Thunder::Core::ThreadPool::Metadata[threadCount];
        std::vector<string> jobsStrings;

        threadPool.Pool().Snapshot(threadCount, info, jobsStrings);

        for (uint8_t i = 0; i < threadCount; ++i) {
            totalRuns += info[i].Runs;
        }

        delete[] info;

        EXPECT_EQ(totalRuns, (queueSize + additionalJobs - cancelJobsCount) * 2);

        threadPool.Stop();

        for (auto& job: jobs) {
            job.Release();
        }
        jobs.clear();
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_Using_Reschedule_SinglePool_SingleJob)
    {
        const uint16_t scheduledTimes[] = {1000, 1000};
        CheckThreadPool_JobType_Submit_Using_Reschedule(1, 1, 1, 0, nullptr, scheduledTimes);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_Using_Reschedule_SinglePool_SingleJob_CancelJobs)
    {
        const uint8_t job = 0;
        const uint16_t scheduledTimes[] = {2000};
        CheckThreadPool_JobType_Submit_Using_Reschedule(1, 1, 0, 1, &job, scheduledTimes);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_Using_Reschedule_SinglePool_MultipleJobs)
    {
        const uint16_t scheduledTimes[] = {1000, 2000, 4000, 1000, 2000, 1000};
        CheckThreadPool_JobType_Submit_Using_Reschedule(1, 5, 1, 0, nullptr, scheduledTimes);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_Using_Reschedule_SinglePool_MultipleJobs_CancelJobs)
    {
        const uint8_t jobs[] = {0, 2};
        const uint16_t scheduledTimes[] = {2000, 2000, 2000, 1000, 2000};
        CheckThreadPool_JobType_Submit_Using_Reschedule(1, 5, 0, sizeof(jobs), jobs, scheduledTimes);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_Using_Reschedule_MultiplePool_MultipleJobs)
    {
        const uint16_t scheduledTimes[] = {3000, 2000, 1000, 1000, 3000, 1000};
        CheckThreadPool_JobType_Submit_Using_Reschedule(5, 5, 1, 0, nullptr, scheduledTimes);
    }
    TEST(Core_ThreadPool, Check_ThreadPool_JobType_Submit_Using_Reschedule_MultiplePool_MultipleJobs_CancelJobs)
    {
        const uint8_t jobs[] = {0, 2};
        const uint16_t scheduledTimes[] = {3000, 2000, 2000, 1000, 2000};
        CheckThreadPool_JobType_Submit_Using_Reschedule(5, 5, 0, sizeof(jobs), jobs, scheduledTimes);
    }

    TEST(Core_ThreadPool, CheckThreadPool_JobType_Reschedule_AfterSubmit)
    {
        uint8_t queueSize = 5;
        uint8_t additionalJobs = 1;
        uint8_t threadCount = 5;
        const uint16_t scheduledTimes[] = {2000, 2000, 3000, 1000, 2000, 1000};
        ThreadPoolTester threadPool(threadCount, 0, queueSize);
        EXPECT_EQ(threadPool.Pool().Count(), threadCount);
        threadPool.Pool().Run();

        std::vector<::Thunder::Core::ProxyType<ThreadJobTester>> jobs;
        // Create Jobs with more than Queue size. i.e, queueSize + additionalJobs
        for (uint16_t i = 0; i < static_cast<uint16_t>(queueSize + additionalJobs); ++i) {
            jobs.push_back(::Thunder::Core::ProxyType<ThreadJobTester>(::Thunder::Core::ProxyType<ThreadJobTester>::Create()));
        }

        for (size_t i = 0; i < jobs.size(); ++i) {
            ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job;
            EXPECT_EQ(jobs[i]->IsIdle(), true);
            job = (jobs[i]->Submit());
            EXPECT_EQ(jobs[i]->IsIdle(), false);

            // Try to get same job again
            ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> jobRetry = (jobs[i]->Reschedule(::Thunder::Core::Time::Now().Add(scheduledTimes[i])));
            EXPECT_EQ(jobs[i]->IsIdle(), false);
            EXPECT_EQ(job.IsValid(), true);

            if (job.IsValid() && (jobs[i]->IsIdle() != true)) {
                if (threadPool.QueueIsFull() == false) {
                    threadPool.SubmitUsingSelfWorker(job);
                } else {
                    threadPool.SubmitUsingExternalWorker(job, ::Thunder::Core::infinite);
                }
            }
        }

        sleep(2);
        for (size_t i = 0; i < jobs.size(); ++i) {
            EXPECT_EQ(jobs[i]->WaitForEvent(MaxJobWaitTime * 3), ::Thunder::Core::ERROR_NONE);
            usleep(500);
            EXPECT_EQ(jobs[i]->IsIdle(), true);
        }

        uint8_t totalRuns = 0;

        ::Thunder::Core::ThreadPool::Metadata* info = new ::Thunder::Core::ThreadPool::Metadata[threadCount];
        std::vector<string> jobsStrings;

        threadPool.Pool().Snapshot(threadCount, info, jobsStrings);

        for (uint8_t i = 0; i < threadCount; ++i) {
            totalRuns += info[i].Runs;
        }

        delete[] info;

        EXPECT_EQ(totalRuns, (queueSize + additionalJobs) * 2);

        threadPool.Stop();

        for (auto& job: jobs) {
            job.Release();
        }
        jobs.clear();
    }
    TEST(Core_ThreadPool, CheckThreadPool_JobType_Reschedule_AfterIdle)
    {
        uint8_t queueSize = 5;
        uint8_t additionalJobs = 1;
        uint8_t threadCount = 5;
        const uint16_t scheduledTimes[] = {1000, 2000, 3000, 1000, 4000, 1000};
        ThreadPoolTester threadPool(threadCount, 0, queueSize);
        EXPECT_EQ(threadPool.Pool().Count(), threadCount);
        threadPool.Pool().Run();

        std::vector<::Thunder::Core::ProxyType<ThreadJobTester>> jobs;
        // Create Jobs with more than Queue size. i.e, queueSize + additionalJobs
        for (uint16_t i = 0; i < static_cast<uint16_t>(queueSize + additionalJobs); ++i) {
            jobs.push_back(::Thunder::Core::ProxyType<ThreadJobTester>(::Thunder::Core::ProxyType<ThreadJobTester>::Create()));
        }

        for (size_t i = 0; i < jobs.size(); ++i) {
            ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> job;
            EXPECT_EQ(jobs[i]->IsIdle(), true);
            job = (jobs[i]->Submit());
            EXPECT_EQ(jobs[i]->IsIdle(), false);

            // Try to get same job again
            ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> jobRetry = (jobs[i]->Reschedule(::Thunder::Core::Time::Now().Add(scheduledTimes[i])));
            EXPECT_EQ(jobs[i]->IsIdle(), false);
            EXPECT_EQ(job.IsValid(), true);

            if (job.IsValid() && (jobs[i]->IsIdle() != true)) {
                if (threadPool.QueueIsFull() == false) {
                    threadPool.SubmitUsingSelfWorker(job);
                } else {
                    threadPool.SubmitUsingExternalWorker(job, ::Thunder::Core::infinite);
                }
            }
        }

        sleep(2);
        for (size_t i = 0; i < jobs.size(); ++i) {
            EXPECT_EQ(jobs[i]->WaitForEvent(MaxJobWaitTime * 3), ::Thunder::Core::ERROR_NONE);
            usleep(500);
            EXPECT_EQ(jobs[i]->IsIdle(), true);
        }

        uint8_t totalRuns = 0;

        ::Thunder::Core::ThreadPool::Metadata* info = new ::Thunder::Core::ThreadPool::Metadata[threadCount];
        std::vector<string> jobsStrings;

        threadPool.Pool().Snapshot(threadCount, info, jobsStrings);

        for (uint8_t i = 0; i < threadCount; ++i) {
            totalRuns += info[i].Runs;
        }

        delete[] info;

        EXPECT_EQ(totalRuns, (queueSize + additionalJobs) * 2);

        threadPool.Stop();

        for (auto& job: jobs) {
            job.Release();
        }
        jobs.clear();
    }

    class LambdaJob : public ::Thunder::Core::IDispatch {
    public:
        LambdaJob() = delete;
        LambdaJob(LambdaJob&&) = delete;
        LambdaJob(const LambdaJob&) = delete;
        LambdaJob& operator=(LambdaJob&&) = delete;
        LambdaJob& operator=(const LambdaJob&) = delete;

        explicit LambdaJob(std::function<void()>&& handler)
            : _handler(std::move(handler))
        {
        }
        ~LambdaJob() override = default;

    public:
        void Dispatch() override
        {
            _handler();
        }

    private:
        std::function<void()> _handler;
    };

    // A worker revoking a job that is executing on another worker must wait for that job to complete,
    // even if the revoking worker is visited first while scanning the pool units.
    TEST(Core_ThreadPool, CheckThreadPool_RevokeFromWorker_WaitsForJobRunningOnOtherWorker)
    {
        constexpr uint8_t jobCount = 2;
        // ThreadPoolTester allows (threadCount - 1) workers to run low priority jobs, so use one
        // extra worker to have both jobs executing concurrently.
        constexpr uint8_t threadCount = jobCount + 1;
        constexpr uint32_t guardTime = MaxJobWaitTime * 5;

        ThreadPoolTester threadPool(threadCount, 0, threadCount);
        ::Thunder::Core::ThreadPool& pool = threadPool.Pool();

        ::Thunder::Core::Event allStarted(false, true);
        ::Thunder::Core::Event revoking(false, true);
        ::Thunder::Core::Event release(false, true);
        std::atomic<uint8_t> started { 0 };
        std::atomic<uint8_t> unit[jobCount] { { 0 }, { 0 } };
        std::atomic<bool> completed[jobCount] { { false }, { false } };
        std::atomic<bool> revokerRan { false };
        std::atomic<bool> targetCompletedOnReturn { false };
        std::atomic<uint32_t> revokeResult { ::Thunder::Core::ERROR_UNAVAILABLE };

        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> jobs[jobCount];

        auto body = [&](const uint8_t self) {
            const uint8_t other = (self == 0 ? 1 : 0);

            uint8_t index = 0;
            while ((index < pool.Count()) && (pool.Id(index) != ::Thunder::Core::Thread::ThreadId())) {
                index++;
            }
            unit[self] = index;

            if (++started == jobCount) {
                allStarted.SetEvent();
            }

            if (allStarted.Lock(guardTime) == ::Thunder::Core::ERROR_NONE) {
                // The job on the lower pool unit is the revoker, so the scan in Revoke hits its own
                // thread before reaching the unit that executes the target job.
                if (unit[self] < unit[other]) {
                    revokerRan = true;
                    revoking.SetEvent();
                    revokeResult = pool.Revoke(jobs[other], guardTime);
                    targetCompletedOnReturn = completed[other].load();
                } else {
                    release.Lock(guardTime);
                }
            }

            completed[self] = true;
        };

        jobs[0] = ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<LambdaJob>::Create([&body]() { body(0); }));
        jobs[1] = ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<LambdaJob>::Create([&body]() { body(1); }));

        pool.Run();
        pool.Submit(jobs[0], 0);
        pool.Submit(jobs[1], 0);

        EXPECT_EQ(revoking.Lock(guardTime), ::Thunder::Core::ERROR_NONE);

        // Give the revoker time to enter Revoke before the target job is allowed to finish.
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        release.SetEvent();

        for (uint32_t waited = 0; ((completed[0] == false) || (completed[1] == false)) && (waited < guardTime); waited += 10) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }

        threadPool.Stop();

        EXPECT_TRUE(revokerRan.load());
        EXPECT_EQ(revokeResult.load(), ::Thunder::Core::ERROR_NONE);
        EXPECT_TRUE(targetCompletedOnReturn.load());

        jobs[0].Release();
        jobs[1].Release();
    }

    // A worker revoking a job that is neither queued nor executing must not report success,
    // while revoking its own running job must still succeed without deadlocking.
    TEST(Core_ThreadPool, CheckThreadPool_RevokeFromWorker_ReturnsUnknownKeyForJobNotRunning)
    {
        ThreadPoolTester threadPool(1, 0, 1);
        ::Thunder::Core::ThreadPool& pool = threadPool.Pool();

        ::Thunder::Core::Event done(false, true);
        std::atomic<uint32_t> idleResult { ::Thunder::Core::ERROR_UNAVAILABLE };
        std::atomic<uint32_t> selfResult { ::Thunder::Core::ERROR_UNAVAILABLE };

        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> idle = ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<LambdaJob>::Create([]() {}));
        ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch> revoker;

        revoker = ::Thunder::Core::ProxyType<::Thunder::Core::IDispatch>(::Thunder::Core::ProxyType<LambdaJob>::Create([&]() {
            idleResult = pool.Revoke(idle, MaxJobWaitTime);
            selfResult = pool.Revoke(revoker, MaxJobWaitTime);
            done.SetEvent();
        }));

        pool.Run();
        pool.Submit(revoker, 0);

        EXPECT_EQ(done.Lock(MaxJobWaitTime * 5), ::Thunder::Core::ERROR_NONE);

        threadPool.Stop();

        EXPECT_EQ(idleResult.load(), ::Thunder::Core::ERROR_UNKNOWN_KEY);
        EXPECT_EQ(selfResult.load(), ::Thunder::Core::ERROR_NONE);

        revoker.Release();
        idle.Release();
    }

} // Core
} // Tests
} // Thunder

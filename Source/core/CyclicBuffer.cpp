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

#include "CyclicBuffer.h"
#include "ProcessInfo.h"
#include "Thread.h"

namespace Thunder {
namespace Core {

    namespace {
        //only if multiple if power of 2
        uint64_t RoundUp(const uint64_t numToRound, const uint64_t multiple)
        {
            return (numToRound + multiple - 1) & ~(multiple - 1);
        }

    }

    CyclicBuffer::CyclicBuffer(const string& fileName, const uint32_t mode, const uint32_t bufferSize, const bool overwrite)
        : _buffer(
              fileName,
              (bufferSize == 0 ? (mode & (~File::CREATE)) : (mode | File::CREATE)),
              (bufferSize == 0 ? 0 : (bufferSize + sizeof(const control))))
        , _offset(0)
        , _windowSize(0)
        , _realBuffer(nullptr)
        , _alert(false)
#ifdef __WINDOWS__
        , _mutex(nullptr)
        , _signal(nullptr)
        , _event(nullptr)
#endif
        , _administration(nullptr)
    {
        ASSERT((mode & Core::File::USER_WRITE) != 0);

        const uint64_t totalSize = _buffer.Size();
        if ((_buffer.IsValid() == true) && (_buffer.Buffer() != nullptr) && (totalSize >= sizeof(struct control)) && ((totalSize - sizeof(struct control)) <= 0xFFFFFFFF)) {

#ifdef __WINDOWS__
            bool initialized = InitializeSynchronization();
            if (initialized == true) {
#endif
                _administration = reinterpret_cast<struct control*>(_buffer.Buffer());
                _realBuffer = (&(_buffer.Buffer()[sizeof(struct control)]));
#ifdef __WINDOWS__
            }
#endif

            if ((bufferSize != 0) && (_administration != nullptr)) {

                #ifndef __WINDOWS__
                pthread_condattr_t cond_attr;

                // default values
                int ret = pthread_condattr_init(&cond_attr);
                ASSERT(ret == 0); DEBUG_VARIABLE(ret);

                ret = pthread_condattr_setpshared(&cond_attr, PTHREAD_PROCESS_SHARED);
                ASSERT(ret == 0); DEBUG_VARIABLE(ret);
#ifndef __APPLE__
                ret = pthread_condattr_setclock(&cond_attr, CLOCK_MONOTONIC);
                ASSERT(ret == 0); DEBUG_VARIABLE(ret);
#endif
                ret = pthread_cond_init(&(_administration->_signal), &cond_attr);
                ASSERT(ret == 0); DEBUG_VARIABLE(ret);

                pthread_mutexattr_t mutex_attr;

                // default values
                ret = pthread_mutexattr_init(&mutex_attr);
                ASSERT(ret == 0); DEBUG_VARIABLE(ret);

                // enable access for threads, also in different processes
                ret = pthread_mutexattr_setpshared(&mutex_attr, PTHREAD_PROCESS_SHARED);
                ASSERT(ret == 0); DEBUG_VARIABLE(ret);

#ifdef __DEBUG__
                ret = pthread_mutexattr_settype(&mutex_attr, PTHREAD_MUTEX_ERRORCHECK);
                ASSERT(ret == 0); DEBUG_VARIABLE(ret);
#endif

                ret = pthread_mutex_init(&(_administration->_mutex), &mutex_attr);
                ASSERT(ret ==0); DEBUG_VARIABLE(ret);
                #endif

                std::atomic_init(&(_administration->_head), static_cast<uint32_t>(0));
                std::atomic_init(&(_administration->_tail), static_cast<uint32_t>(0));
                std::atomic_init(&(_administration->_agents), static_cast<uint32_t>(0));
                std::atomic_init(&(_administration->_state), static_cast<uint16_t>(state::UNLOCKED /* state::EMPTY */ | (overwrite ? state::OVERWRITE : 0)));
                _administration->_lockPID = 0;
                _administration->_size = static_cast<uint32_t>(_buffer.Size() - sizeof(struct control));

                _administration->_reserved = 0;
                _administration->_reservedWritten = 0;

                std::atomic_init(&(_administration->_reservedPID), static_cast<pid_t>(0));

                _administration->_tailIndexMask = 1;
                _administration->_roundCountModulo = 1L << 31;
                while (_administration->_tailIndexMask < _administration->_size) {
                    _administration->_tailIndexMask = (_administration->_tailIndexMask << 1) + 1;
                    _administration->_roundCountModulo = _administration->_roundCountModulo >> 1;
                }
            }
        } else if (_buffer.IsValid() == true) {
            TRACE_L1("CyclicBuffer mapping rejected: size=%llu control=%zu\n",
                static_cast<unsigned long long>(totalSize), sizeof(struct control));
        }
    }

    CyclicBuffer::CyclicBuffer(Core::DataElementFile& buffer, const bool initiator, const uint32_t offset, const uint32_t bufferSize, const bool overwrite)
        : _buffer(buffer)
        , _offset(RoundUp(offset, sizeof(void*)))
        , _windowSize(bufferSize)
        , _realBuffer(nullptr)
        , _alert(false)
#ifdef __WINDOWS__
        , _mutex(nullptr)
        , _signal(nullptr)
        , _event(nullptr)
#endif
        , _administration(nullptr)
    {
        // Adapt the offset to a system aligned pointer value :-)
        // 64 bit arithmetic, so neither the alignment nor the range check below can wrap.
        const uint64_t totalSize = _buffer.Size();
        const uint64_t actual_offset = _offset;
        uint64_t actual_bufferSize = 0;
        if (bufferSize == 0) {
            actual_bufferSize = actual_offset <= totalSize ? totalSize - actual_offset : 0;
        } else {
            actual_bufferSize = bufferSize <= totalSize ? bufferSize : 0;
        }

        // The window must fit in the buffer, hold at least the control block and its size must fit the 32 bit _size.
        if (((actual_offset + actual_bufferSize) <= totalSize) && (actual_bufferSize >= sizeof(struct control)) && ((actual_bufferSize - sizeof(struct control)) <= 0xFFFFFFFF)) {
            bool initialized = _buffer.IsValid();
#ifdef __WINDOWS__
            if (initialized == true) {
                initialized = InitializeSynchronization();
            }
#endif

            if (initialized == true) {
                _realBuffer = &(_buffer.Buffer()[sizeof(struct control) + actual_offset]);
                _administration = reinterpret_cast<struct control*>(&(_buffer.Buffer()[actual_offset]));
            }

            if ((initiator == true) && (_administration != nullptr)) {

#ifndef __WINDOWS__
                pthread_condattr_t cond_attr;

                // default values
                int ret = pthread_condattr_init(&cond_attr);
                ASSERT(ret == 0); DEBUG_VARIABLE(ret);

                ret = pthread_condattr_setpshared(&cond_attr, PTHREAD_PROCESS_SHARED);
                ASSERT(ret == 0); DEBUG_VARIABLE(ret);

#ifndef __APPLE__
                ret = pthread_condattr_setclock(&cond_attr, CLOCK_MONOTONIC);
                ASSERT(ret == 0); DEBUG_VARIABLE(ret);
#endif

                ret = pthread_cond_init(&(_administration->_signal), &cond_attr);
                ASSERT(ret == 0); DEBUG_VARIABLE(ret);

                pthread_mutexattr_t mutex_attr;

                // default values
                ret = pthread_mutexattr_init(&mutex_attr);
                ASSERT(ret == 0); DEBUG_VARIABLE(ret);

                // enable access for threads, also in different processes
                ret = pthread_mutexattr_setpshared(&mutex_attr, PTHREAD_PROCESS_SHARED);
                ASSERT(ret == 0); DEBUG_VARIABLE(ret);

#ifdef __DEBUG__
                ret = pthread_mutexattr_settype(&mutex_attr, PTHREAD_MUTEX_ERRORCHECK);
                ASSERT(ret == 0); DEBUG_VARIABLE(ret);
#endif

                ret = pthread_mutex_init(&(_administration->_mutex), &mutex_attr);
                ASSERT(ret ==0); DEBUG_VARIABLE(ret);
#endif

                std::atomic_init(&(_administration->_head), static_cast<uint32_t>(0));
                std::atomic_init(&(_administration->_tail), static_cast<uint32_t>(0));
                std::atomic_init(&(_administration->_agents), static_cast<uint32_t>(0));
                std::atomic_init(&(_administration->_state), static_cast<uint16_t>(state::UNLOCKED /* state::EMPTY */ | (overwrite ? state::OVERWRITE : 0)));
                _administration->_lockPID = 0;
                _administration->_size = static_cast<uint32_t>(actual_bufferSize - sizeof(struct control));

                _administration->_reserved = 0;
                _administration->_reservedWritten = 0;

                std::atomic_init(&(_administration->_reservedPID), static_cast<pid_t>(0));

                _administration->_tailIndexMask = 1;
                _administration->_roundCountModulo = 1L << 31;
                while (_administration->_tailIndexMask < _administration->_size) {
                    _administration->_tailIndexMask = (_administration->_tailIndexMask << 1) + 1;
                    _administration->_roundCountModulo = _administration->_roundCountModulo >> 1;
                }
            }
        } else {
            TRACE_L1("CyclicBuffer window rejected: offset=%llu size=%llu total=%llu control=%zu\n",
                static_cast<unsigned long long>(actual_offset), static_cast<unsigned long long>(actual_bufferSize),
                static_cast<unsigned long long>(totalSize), sizeof(struct control));
        }
    }

    CyclicBuffer::~CyclicBuffer()
    {
    }

    bool CyclicBuffer::Open()
    {
        bool loaded = (_administration != nullptr);

        if (loaded == false) {
            loaded = _buffer.Load();

            if (loaded == true) {
                const uint64_t totalSize = _buffer.Size();
                const uint64_t windowSize = ((_windowSize == 0) && (_offset <= totalSize)) ? totalSize - _offset : _windowSize;

                loaded = ((_buffer.Buffer() != nullptr) && (_offset <= totalSize) && (windowSize <= (totalSize - _offset)) && (windowSize >= sizeof(struct control)) && ((windowSize - sizeof(struct control)) <= 0xFFFFFFFF));

                if (loaded == true) {
#ifdef __WINDOWS__
                    loaded = InitializeSynchronization();
                    if (loaded == true) {
#endif
                        _realBuffer = &(_buffer.Buffer()[sizeof(struct control) + _offset]);
                        _administration = reinterpret_cast<struct control*>(&(_buffer.Buffer()[_offset]));
#ifdef __WINDOWS__
                    }
#endif
                } else {
                    TRACE_L1("CyclicBuffer window rejected: offset=%llu size=%llu total=%llu control=%zu\n",
                        static_cast<unsigned long long>(_offset), static_cast<unsigned long long>(windowSize),
                        static_cast<unsigned long long>(totalSize), sizeof(struct control));
                }
            }
        }

        return (loaded);
    }

#ifdef __WINDOWS__
    bool CyclicBuffer::InitializeSynchronization()
    {
        if (_mutex == nullptr) {
            string strippedName(Core::File::PathName(_buffer.Name()) + Core::File::FileName(_buffer.Name()));
            if (_offset != 0) {
                strippedName = strippedName + '_' + Core::NumberType<uint64_t>(_offset).Text();
            }
            _mutex = CreateSemaphore(nullptr, 1, 1, (strippedName + ".mutex").c_str());
            if (_mutex != nullptr) {
                _signal = CreateSemaphore(nullptr, 0, 0x7FFFFFFF, (strippedName + ".signal").c_str());
                if (_signal != nullptr) {
                    _event = CreateEvent(nullptr, FALSE, FALSE, (strippedName + ".event").c_str());
                }
            }

            if ((_mutex == nullptr) || (_signal == nullptr) || (_event == nullptr)) {
                TRACE_L1("CyclicBuffer synchronization creation failed: error=%lu\n", GetLastError());
                if (_signal != nullptr) {
                    CloseHandle(_signal);
                    _signal = nullptr;
                }
                if (_mutex != nullptr) {
                    CloseHandle(_mutex);
                    _mutex = nullptr;
                }
            }
        }

        return ((_mutex != nullptr) && (_signal != nullptr) && (_event != nullptr));
    }
#endif

    void CyclicBuffer::Close()
    {
        VARIABLE_IS_NOT_USED bool result = _buffer.Destroy();
        ASSERT(result);
        _realBuffer = nullptr;
        _administration = nullptr;
    }

    void CyclicBuffer::AdminLock()
    {
#ifdef __POSIX__
        int ret = pthread_mutex_lock(&(_administration->_mutex));
        ASSERT(ret == 0); DEBUG_VARIABLE(ret);
#else
#ifdef __DEBUG__
        if (::WaitForSingleObjectEx(_mutex, 2000, FALSE) != WAIT_OBJECT_0) {
            // Seems we did not get the lock within 2S :-(
            ASSERT(false);
        }
#else
        ::WaitForSingleObjectEx(_mutex, INFINITE, FALSE);
#endif
#endif
    }

    // This is in MS...
    uint32_t CyclicBuffer::SignalLock(const uint32_t waitTime)
    {

        uint32_t result = waitTime;

        if (waitTime != Core::infinite) {
#ifdef __POSIX__
            struct timespec structTime = {0,0};

            clock_gettime(CLOCK_MONOTONIC, &structTime);

            structTime.tv_nsec += ((waitTime % 1000) * 1000 * 1000); /* remainder, milliseconds to nanoseconds */
            structTime.tv_sec += (waitTime / 1000); // + (structTime.tv_nsec / 1000000000); /* milliseconds to seconds */
            structTime.tv_nsec = structTime.tv_nsec % 1000000000;

            if (pthread_cond_timedwait(&(_administration->_signal), &(_administration->_mutex), &structTime) != 0) {
                struct timespec nowTime = {0,0};

                clock_gettime(CLOCK_MONOTONIC, &nowTime);
                if (nowTime.tv_nsec > structTime.tv_nsec) {

                    result = (nowTime.tv_sec - structTime.tv_sec) * 1000 + ((nowTime.tv_nsec - structTime.tv_nsec) / 1000000);
                } else {

                    result = (nowTime.tv_sec - structTime.tv_sec - 1) * 1000 + ((1000000000 - (structTime.tv_nsec - nowTime.tv_nsec)) / 1000000);
                }
                TRACE_L1("End wait. %d\n", result);
            }
#else
            if (::WaitForSingleObjectEx(_signal, waitTime, FALSE) == WAIT_OBJECT_0) {

                // Calculate the time we used, and subtract it from the waitTime.
                result = 100;
            }
#endif

            // We can not wait longer than the set time.
            ASSERT(result <= waitTime);
        } else {
#ifdef __POSIX__
            pthread_cond_wait(&(_administration->_signal), &(_administration->_mutex));
#else
            ::WaitForSingleObjectEx(_signal, INFINITE, FALSE);
#endif
        }
        return (result);
    }

    void CyclicBuffer::AdminUnlock()
    {
#ifdef __POSIX__
        int ret = pthread_mutex_unlock(&(_administration->_mutex));
        ASSERT(ret == 0); DEBUG_VARIABLE(ret);
#else
        ReleaseSemaphore(_mutex, 1, nullptr);
#endif
    }
    /* virtual */ void CyclicBuffer::DataAvailable()
    {
    }

    void CyclicBuffer::Reevaluate()
    {

        // See if we need to have some interested actor reevaluate its state..
        if (_administration->_agents.load() > 0) {

#ifdef __POSIX__
            for (int index = _administration->_agents.load(); index != 0; index--) {
                pthread_cond_signal(&(_administration->_signal));
            }
#else
            ReleaseSemaphore(_signal, _administration->_agents.load(), nullptr);
#endif
            uint8_t count = 0;

            // Wait till all waiters have seen the trigger..
            while (_administration->_agents.load() > 0) {
                Core::Thread::Yield(count);
            }
        }
    }

    void CyclicBuffer::Alert()
    {

        // Lock the administrator..
        AdminLock();

        _alert = true;

        Reevaluate();

        AdminUnlock();
    }

    uint32_t CyclicBuffer::Read(uint8_t buffer[], const uint32_t length, bool partialRead)
    {
        ASSERT(length <= _administration->_size);
        ASSERT(IsValid() == true);

        bool foundData = false;
        uint32_t result = 0;
        uint32_t oldTail = 0;
        uint32_t head = 0;
        uint32_t offset = 0;

        ASSERT(length > 0);

        while (!foundData) {
            oldTail = _administration->_tail;
            head = _administration->_head;
            offset = oldTail & _administration->_tailIndexMask;

            result = Used(head, offset);
            if (result == 0) {
                //no data, no need in trying reading
                break;
            }

            Cursor cursor(*this, oldTail, length);
            result = GetReadSize(cursor);

            //data was found if result is greater than 0 and the tail was not moved by the writer.
            //If it was moved, the package size could have been overwritten
            //by random data and can be invalid - we cannot trust it
            if ((result == 0) || (oldTail != _administration->_tail)) {
                foundData = false;
            } else {
                foundData = true;

                ASSERT(result != 0);
                ASSERT((result <= length) || ((result > length) && (partialRead == true)));

                //if does not allow partial read, we found a data, but it is too small to fit
                if ((result <= length) || ((result > length) && (partialRead == true))) {
                    uint32_t bufferLength = std::min(length, result);

                    offset += cursor.Offset();
                    uint32_t roundCount = oldTail / (1 + _administration->_tailIndexMask);
                    if ((offset + result) < _administration->_size) {
                        memcpy(buffer, _realBuffer + offset, bufferLength);

                        uint32_t newTail = offset + result + roundCount * (1 + _administration->_tailIndexMask);
                        if (!_administration->_tail.compare_exchange_weak(oldTail, newTail)) {
                            foundData = false;
                        }
                    } else {
                        uint32_t newOffset = 0;

                        if (_administration->_size < offset) {
                            const uint32_t skip = offset - _administration->_size;
                            newOffset = skip + bufferLength;
                            ::memcpy(buffer, _realBuffer + skip, bufferLength);
                        } else {
                            const uint32_t part1 = _administration->_size - offset;
                            newOffset = result - part1;
                            ::memcpy(buffer, _realBuffer + offset, std::min(part1, bufferLength));

                            if (part1 < bufferLength) {
                                ::memcpy(buffer + part1, _realBuffer, bufferLength - part1);
                            }
                        }

                        // Add one round, but prevent overflow.
                        roundCount = (roundCount + 1) % _administration->_roundCountModulo;
                        uint32_t newTail = newOffset + roundCount * (1 + _administration->_tailIndexMask);
                        if (!_administration->_tail.compare_exchange_weak(oldTail, newTail)) {
                            foundData = false;
                        }
                    }
                }
            }
        }

         return (result);
    }

    uint32_t CyclicBuffer::Write(const uint8_t buffer[], const uint32_t length)
    {
        INTERNAL_ASSERT(length < _administration->_size);
        INTERNAL_ASSERT(IsValid() == true);

        uint32_t head = _administration->_head;
        uint32_t tail = _administration->_tail;
        uint32_t writeStart = head;
        bool shouldMoveHead = true;

        if (_administration->_reservedPID != 0) {
#ifdef __WINDOWS__
            // We are writing because of reservation.
            INTERNAL_ASSERT(_administration->_reservedPID == ::GetCurrentProcessId());
#else
            // We are writing because of reservation.
            INTERNAL_ASSERT(_administration->_reservedPID == ::getpid());
#endif
            // Check if we are not writing more than reserved.
            uint32_t newReservedWritten = _administration->_reservedWritten + length;
            INTERNAL_ASSERT(newReservedWritten <= _administration->_reserved);

            // Set up everything for actual write operation.
            writeStart = (head + _administration->_reservedWritten) % _administration->_size;

            // Update amount written.
            _administration->_reservedWritten = newReservedWritten;

            if (newReservedWritten == _administration->_reserved) {
                // We have all the data that was reserved for, clear reserving PID.
                _administration->_reservedPID = 0;
            } else {
                // Not yet all data, hold off with moving head.
                shouldMoveHead = false;
            }
        } else {
            if ((length >= Size()) || (((_administration->_state.load() & state::OVERWRITE) == 0) && (length >= Free())))
                return 0;

            // A write without reservation, make sure we have the space.
            AssureFreeSpace(length);

            // Just start writing after head.
            writeStart = head;
        }

        // Perform actual copy.
        uint32_t writeEnd = (writeStart + length) % _administration->_size;
        if (writeEnd >= writeStart) {
            // Easy case: one pass.
            memcpy(_realBuffer + writeStart, buffer, length);
        } else {
            // Copying beyond end of buffer, do in two passes.
            uint32_t firstLength = _administration->_size - writeStart;
            uint32_t secondLength = length - firstLength;

            memcpy(_realBuffer + writeStart, buffer, firstLength);
            memcpy(_realBuffer, buffer + firstLength, secondLength);
        }

        if (shouldMoveHead) {
            bool startingEmpty = (Used() == 0);
            _administration->_head = writeEnd;

            if (startingEmpty) {
                // Was empty before, tell observers about new data.
                AdminLock();

                Reevaluate();
                DataAvailable();

                AdminUnlock();
            } else {
                //The tail moved during write which could mean the reader read everything from the buffer
                //and won't be notified about new data coming in, because the writer thinks it is not empty.
                //Make sure the used size (based on the new tail position) is greater than 0
                if ((tail != _administration->_tail) && (Used() > 0)) {
                    DataAvailable();
                }
            }
        }

            return length;
        }

    void CyclicBuffer::AssureFreeSpace(uint32_t required)
    {
        uint32_t oldTail = _administration->_tail;
        uint32_t tail = oldTail & _administration->_tailIndexMask;
        uint32_t free = Free(_administration->_head, tail);

        while (free <= required) {
            uint32_t remaining = (required + 1) - free;
            Cursor cursor(*this, oldTail, remaining);
            uint32_t offset = GetOverwriteSize(cursor);
            ASSERT((offset + free) >= required);

            uint32_t newTail = cursor.GetCompleteTail(offset);

            if (std::atomic_compare_exchange_weak(&(_administration->_tail), &oldTail, newTail) == false) {
                oldTail = _administration->_tail;
                tail = oldTail & _administration->_tailIndexMask;
                free = Free(_administration->_head, tail);
            } else {
                free = Free(_administration->_head, newTail & _administration->_tailIndexMask);
                ASSERT(Free() >= required);
            }
        }
    }

    uint32_t CyclicBuffer::Reserve(const uint32_t length)
    {
        pid_t processId;
        pid_t expectedProcessId = 0;

#ifdef __WINDOWS__
        processId = GetCurrentProcessId();
#else
        processId = ::getpid();
#endif

        if ((length >= Size()) || (((_administration->_state.load() & state::OVERWRITE) == 0) && (length >= Free())))
            return Core::ERROR_INVALID_INPUT_LENGTH;

        bool noOtherReservation = atomic_compare_exchange_strong(&(_administration->_reservedPID), &expectedProcessId, processId);
        INTERNAL_ASSERT(noOtherReservation);

        if (!noOtherReservation)
            return Core::ERROR_ILLEGAL_STATE;

        uint32_t actualLength = length;
        if (length >= _administration->_size) {
            // Maximum write size is _administration->_size-1, to differentiate from empty situation.
            actualLength = _administration->_size - 1;
        }

        AssureFreeSpace(actualLength);
        INTERNAL_ASSERT(actualLength <= Free());

        _administration->_reserved = actualLength;
        _administration->_reservedWritten = 0;

        return actualLength;
    }

    uint32_t CyclicBuffer::Lock(const bool dataPresent, const uint32_t waitTime)
    {
        uint32_t result = Core::ERROR_TIMEDOUT;
        uint32_t timeLeft = waitTime;

        // Lock can not be called recursive, unlock if you would like to lock it..
        ASSERT(_administration->_lockPID == 0);

        // Lock the administrator..
        AdminLock();

        do {

            if ((((_administration->_state.load()) & state::LOCKED) != state::LOCKED) && ((dataPresent == false) || (Used() > 0))) {
                std::atomic_fetch_or(&(_administration->_state), static_cast<uint16_t>(state::LOCKED));

                // Remember that we, as a process, took the lock
                _administration->_lockPID = Core::ProcessInfo().Id();
                result = Core::ERROR_NONE;
            } else if (timeLeft > 0) {

                _administration->_agents++;

                AdminUnlock();

                timeLeft = SignalLock(timeLeft);

                _administration->_agents--;

                AdminLock();

                if (_alert == true) {
                    _alert = false;
                    result = Core::ERROR_ASYNC_ABORTED;
                }
            }

        } while ((timeLeft > 0) && (result == Core::ERROR_TIMEDOUT));

        AdminUnlock();

        return (result);
    }

    uint32_t CyclicBuffer::Unlock()
    {

        uint32_t result(Core::ERROR_ILLEGAL_STATE);

        // Lock the administrator..
        AdminLock();

        // Lock can not be called recursive, unlock if you would like to lock it..
        ASSERT(_administration->_lockPID == Core::ProcessInfo().Id());
        ASSERT((_administration->_state.load() & state::LOCKED) == state::LOCKED);

        // Only unlock if it is "our" lock.
        if (_administration->_lockPID == Core::ProcessInfo().Id()) {

            _administration->_lockPID = 0;
            std::atomic_fetch_and(&(_administration->_state), static_cast<uint16_t>(~state::LOCKED));

            Reevaluate();

            result = Core::ERROR_NONE;
        }

        AdminUnlock();

        return (result);
    }

    uint32_t CyclicBuffer::Peek(uint8_t buffer[], const uint32_t length) const
    {
        ASSERT(length <= _administration->_size);
        ASSERT(IsValid() == true);

        bool foundData = false;

        uint32_t result = 0;
        while (!foundData) {
            uint32_t oldTail = _administration->_tail;
            uint32_t tail = oldTail & _administration->_tailIndexMask;
            result = Used(_administration->_head, oldTail);

            if (result == 0) {
                // No data.
                return 0;
            }

            // Clip to the requested length to read if required, and not more.
            if (result > length) {
                result = length;
            }

            uint32_t readEnd = tail + result;

            if (readEnd < _administration->_size) {
                // Can be done in one pass.
                memcpy(buffer, _realBuffer + tail, result);
            } else {
                // Needs to be done in two passes.
                uint32_t firstLength = _administration->_size - tail;
                uint32_t secondLength = length - firstLength;

                memcpy(buffer, _realBuffer + tail, firstLength);
                memcpy(buffer + firstLength, _realBuffer, secondLength);
            }

            // We found valid data if the tail is still where it was when we started.
            foundData = (_administration->_tail == oldTail);
        }

        return (result);
    }

    /* virtual */ uint32_t CyclicBuffer::GetOverwriteSize(Cursor& cursor)
    {
        // Easy case: just return requested bytes.
        return cursor.Size();
    }

    /* virtual */ uint32_t CyclicBuffer::GetReadSize(Cursor& cursor)
    {
        // Easy case: just return requested bytes.
        return cursor.Size();
    }
}
} // namespace Thunder::Core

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

#ifndef IITERATOR_H_INCLUDED
#define IITERATOR_H_INCLUDED

#include "Module.h"
#include "Portability.h"
#include "Trace.h"

#include <map>

namespace Thunder {
namespace Core {
    struct IIterator {
        virtual ~IIterator() = default;
        virtual bool Next() = 0;
        virtual bool Previous() = 0;
        virtual void Reset(const uint32_t position) = 0;
        virtual bool IsValid() const = 0;
        virtual uint32_t Index() const = 0;
        virtual uint32_t Count() const = 0;
    };

    template <typename CONTAINER, typename ELEMENT, typename ITERATOR = typename CONTAINER::iterator>
    class IteratorType : public IIterator {
    public:
        IteratorType()
            : m_Container(nullptr)
            , m_Iterator()
            , m_Index(0)
        {
        }
        IteratorType(CONTAINER& container)
            : m_Container(&container)
            , m_Iterator(container.begin())
            , m_Index(0)
        {
        }
        IteratorType(CONTAINER& container, ITERATOR startPoint)
            : m_Container(&container)
            , m_Iterator(startPoint)
            , m_Index(1)
        {
            /* Calculate the index.... */
            ITERATOR index = m_Container->begin();

            // Move forward the requested number of steps..
            while (index != m_Iterator) {
                m_Index++;
                index++;
            }
        }
        IteratorType(const IteratorType&) = delete;
        IteratorType& operator=(const IteratorType&) = delete;

        IteratorType(IteratorType&& move) noexcept
            : m_Container(move.m_Container)
            , m_Iterator()
            , m_Index(0)
        {
            if (m_Container != nullptr) {
                m_Iterator = m_Container->begin();
            }

            move.m_Container = nullptr;
            move.m_Iterator = ITERATOR();
            move.m_Index = 0;
        }
        ~IteratorType() override = default;

        IteratorType& operator=(IteratorType&& move) noexcept
        {
            if (this != &move) {
                m_Container = move.m_Container;
                m_Iterator = (m_Container != nullptr ? ITERATOR(m_Container->begin()) : ITERATOR());
                m_Index = 0;

                move.m_Container = nullptr;
                move.m_Iterator = ITERATOR();
                move.m_Index = 0;
            }
            return (*this);
        }

    public:
        virtual bool IsValid() const
        {
            return ((m_Index > 0) && (m_Index <= Count()));
        }

        virtual void Reset(const uint32_t position)
        {
            if (m_Container != nullptr) {
                if (position == 0) {
                    m_Iterator = m_Container->begin();
                    m_Index = 0;
                } else if (position > Count()) {
                    m_Iterator = m_Container->end();
                    m_Index = Count() + 1;
                } else if ((position < m_Index) && ((m_Index - position) < position)) {
                    // Better that we walk back from where we are ;-)
                    while (m_Index != position) {
                        m_Index--;
                        m_Iterator--;
                    }
                } else {
                    m_Iterator = m_Container->begin();
                    m_Index = position;

                    // Move forward the requested number of steps..
                    for (uint32_t teller = 1; teller < position; teller++) {
                        m_Iterator++;
                    }

                    ASSERT(m_Iterator != m_Container->end());
                }
            }
        }

        virtual bool Previous()
        {
            if ((m_Container != nullptr) && (m_Index != 0)) {
                if (m_Index > 1) {
                    m_Iterator--;
                }
                m_Index--;

                ASSERT((m_Index != 0) || (m_Iterator == m_Container->begin()));
            }
            return (IsValid());
        }

        virtual bool Next()
        {
            if ((m_Container != nullptr) && (m_Index != Count() + 1)) {
                m_Index++;

                if (m_Index != 1) {
                    m_Iterator++;

                    ASSERT((m_Index != (Count() + 1)) || (m_Iterator == m_Container->end()));
                }
            }
            return (IsValid());
        }

        virtual uint32_t Index() const
        {
            return (m_Index);
        }

        virtual uint32_t Count() const
        {
            return (m_Container == nullptr ? 0 : static_cast<uint32_t>(m_Container->size()));
        }

        inline ELEMENT& Current()
        {
            ASSERT(IsValid());

                return (*m_Iterator);
        }

        inline const ELEMENT& Current() const
        {
            ASSERT(IsValid());

            return (*m_Iterator);
        }

        inline ELEMENT operator->()
        {
            ASSERT(IsValid());

            return (*m_Iterator);
        }

        inline ELEMENT operator->() const
        {
            ASSERT(IsValid());

            return (*m_Iterator);
        }

        inline ELEMENT operator*()
        {
            ASSERT(IsValid());

            return (*m_Iterator);
        }

        inline const ELEMENT operator*() const
        {
            ASSERT(IsValid());

            return (m_Iterator.operator*());
        }

    protected:
        inline CONTAINER* Container()
        {
            return (m_Container);
        }
        inline const CONTAINER* Container() const
        {
            return (m_Container);
        }
        inline void Container(CONTAINER& container) {
            m_Container = &container;
            m_Iterator = m_Container->begin();
            m_Index = 0;
        }

    private:
        CONTAINER* m_Container;
        mutable ITERATOR m_Iterator;
        mutable uint32_t m_Index;
    };

    template <typename CONTAINER, typename ELEMENT, typename KEY, typename ITERATOR = typename CONTAINER::iterator>
    class IteratorMapType : public IIterator {
    public:
        IteratorMapType()
            : m_Container(nullptr)
            , m_Iterator()
            , m_Index(0)
        {
        }
        IteratorMapType(CONTAINER& container)
            : m_Container(&container)
            , m_Iterator(container.begin())
            , m_Index(0)
        {
        }
        IteratorMapType(CONTAINER& container, ITERATOR& startPoint)
            : m_Container(&container)
            , m_Iterator(startPoint)
            , m_Index(1)
        {
            /* Calculate the index.... */
            ITERATOR index = m_Container->begin();

            // Move forward the requested number of steps..
            while (index != m_Iterator) {
                m_Index++;
                index++;
            }
        }
        IteratorMapType(const IteratorMapType&) = delete;
        IteratorMapType& operator=(const IteratorMapType&) = delete;

        IteratorMapType(IteratorMapType&& move) noexcept
            : m_Container(move.m_Container)
            , m_Iterator()
            , m_Index(0)
        {
            if (m_Container != nullptr) {
                m_Iterator = m_Container->begin();
            }

            move.m_Container = nullptr;
            move.m_Iterator = ITERATOR();
            move.m_Index = 0;
        }
        ~IteratorMapType() override = default;

        IteratorMapType& operator=(IteratorMapType&& move) noexcept
        {
            if (this != &move) {
                m_Container = move.m_Container;
                m_Iterator = (m_Container != nullptr ? ITERATOR(m_Container->begin()) : ITERATOR());
                m_Index = 0;

                move.m_Container = nullptr;
                move.m_Iterator = ITERATOR();
                move.m_Index = 0;
            }
            return (*this);
        }

    public:
        virtual bool IsValid() const
        {
            return ((m_Index > 0) && (m_Index <= Count()));
        }

        virtual void Reset(const uint32_t position)
        {
            if (m_Container != nullptr) {
                if (position == 0) {
                    m_Iterator = m_Container->begin();
                    m_Index = 0;
                } else if (position > Count()) {
                    m_Iterator = m_Container->end();
                    m_Index = Count() + 1;
                } else if ((position < m_Index) && ((m_Index - position) < position)) {
                    // Better that we walk back from where we are ;-)
                    while (m_Index != position) {
                        m_Index--;
                        m_Iterator--;
                    }
                } else {
                    m_Iterator = m_Container->begin();
                    m_Index = position;

                    // Move forward the requested number of steps..
                    for (uint32_t teller = 1; teller < position; teller++) {
                        m_Iterator++;
                    }

                    ASSERT(m_Iterator != m_Container->end());
                }
            }
        }

        virtual bool Previous()
        {
            if ((m_Container != nullptr) && (m_Index != 0)) {
                if (m_Index > 1) {
                    m_Iterator--;
                }
                m_Index--;

                ASSERT((m_Index != 0) || (m_Iterator == m_Container->begin()));
            }
            return (IsValid());
        }

        virtual bool Next()
        {
            if ((m_Container != nullptr) && (m_Index != Count() + 1)) {
                m_Index++;

                if (m_Index != 1) {
                    m_Iterator++;

                    ASSERT((m_Index != (Count() + 1)) || (m_Iterator == m_Container->end()));
                }
            }
            return (IsValid());
        }

        virtual uint32_t Index() const
        {
            return (m_Index);
        }

        virtual uint32_t Count() const
        {
            return (m_Container == nullptr ? 0 : static_cast<uint32_t>(m_Container->size()));
        }

        inline KEY Key() const
        {
            ASSERT(IsValid());

            return (*m_Iterator).first;
        }

        inline ELEMENT& Current()
        {
            ASSERT(IsValid());

            return (*m_Iterator).second;
        }

        inline const ELEMENT& Current() const
        {
            ASSERT(IsValid());

            return (*m_Iterator).second;
        }

        inline ELEMENT operator->()
        {
            ASSERT(IsValid());

            return (*m_Iterator).second;
        }

        inline const ELEMENT operator->() const
        {
            ASSERT(IsValid());

            return (*m_Iterator).second;
        }

        inline ELEMENT operator*()
        {
            ASSERT(IsValid());

            return (*m_Iterator).second;
        }

        inline const ELEMENT operator*() const
        {
            ASSERT(IsValid());

            return (*m_Iterator).second;
        }

    protected:
        inline std::map<KEY, ELEMENT>* Container()
        {
            return (m_Container);
        }
        inline const std::map<KEY, ELEMENT>* Container() const
        {
            return (m_Container);
        }

    private:
        CONTAINER* m_Container;
        mutable ITERATOR m_Iterator;
        mutable uint32_t m_Index;
    };

    template <typename CONTAINER, typename ELEMENT, typename ITERATOR = typename CONTAINER::iterator>
    class LockableIteratorType : public IteratorType<CONTAINER, ELEMENT, ITERATOR> {
    public:
        LockableIteratorType()
            : IteratorType<CONTAINER, ELEMENT, ITERATOR>()
        {
        }
        LockableIteratorType(CONTAINER& container)
            : IteratorType<CONTAINER, ELEMENT, ITERATOR>(container)
        {
            container.ReadLock();
        }
        LockableIteratorType(CONTAINER& container, ITERATOR& startPoint)
            : IteratorType<CONTAINER, ELEMENT, ITERATOR>(container, startPoint)
        {
            container.ReadLock();
        }
        LockableIteratorType(const LockableIteratorType&) = delete;
        LockableIteratorType& operator=(const LockableIteratorType&) = delete;

        // The read lock held on the container is transferred to the new iterator.
        LockableIteratorType(LockableIteratorType&& move) noexcept
            : IteratorType<CONTAINER, ELEMENT, ITERATOR>(std::move(move))
        {
        }
        ~LockableIteratorType() override
        {
            if (IteratorType<CONTAINER, ELEMENT, ITERATOR>::Container() != nullptr) {
                IteratorType<CONTAINER, ELEMENT, ITERATOR>::Container()->ReadUnlock();
            }
        }

        LockableIteratorType& operator=(LockableIteratorType&& move) noexcept
        {
            if (this != &move) {
                if (IteratorType<CONTAINER, ELEMENT, ITERATOR>::Container() != nullptr) {
                    IteratorType<CONTAINER, ELEMENT, ITERATOR>::Container()->ReadUnlock();
                }

                IteratorType<CONTAINER, ELEMENT, ITERATOR>::operator=(std::move(move));
            }

            return (*this);
        }
    };
}
} // namespace Core

#endif

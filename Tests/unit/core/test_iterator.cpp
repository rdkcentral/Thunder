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

#include <gtest/gtest.h>

#ifndef MODULE_NAME
#include "../Module.h"
#endif

#include <core/core.h>

#include <memory>
#include <utility>

namespace Thunder {
namespace Tests {
namespace Core {

    class DataClass {
    public:
        DataClass() = delete;

        DataClass(uint8_t value)
            : _value(value)
        {
        }

        ~DataClass()
        {
        }

        uint8_t Value()
        {
            return _value;
        }
    private:
        uint8_t _value;
    };

    template <typename CONTAINER, typename ELEMENT>
    class IteratorClass : public ::Thunder::Core::IteratorType<CONTAINER, ELEMENT>
    {
    private:
        typedef ::Thunder::Core::IteratorType<CONTAINER, ELEMENT> BaseClass;
    public:
        IteratorClass() =delete;

        IteratorClass(CONTAINER& container)
            : BaseClass(container)
        {
            EXPECT_EQ(container, *(BaseClass::Container()));
        }

        ~IteratorClass()
        {
        }
    };

    template <typename CONTAINER, typename ELEMENT, typename KEY>
    class IteratorMapClass : public ::Thunder::Core::IteratorMapType<CONTAINER, ELEMENT, KEY>
    {
    private:
        typedef ::Thunder::Core::IteratorMapType<CONTAINER, ELEMENT, KEY> BaseClass;

    public:
        IteratorMapClass() = delete;

        IteratorMapClass(CONTAINER& container)
            : BaseClass(container)
        {
            EXPECT_EQ(container, *(BaseClass::Container()));
        }

        ~IteratorMapClass()
        {
        }
    };

    typedef IteratorClass<std::list<DataClass*>, DataClass*> DataIterator;
    typedef IteratorMapClass<std::map<uint8_t, DataClass*>, DataClass*, uint8_t> DataMapIterator;

    class LockCountingContainer {
    public:
        using iterator = std::list<uint8_t>::iterator;

        LockCountingContainer()
            : _data{1, 2, 3}
            , _lockCount(0)
            , _unlockCount(0)
        {
        }

        iterator begin() { return _data.begin(); }
        iterator end() { return _data.end(); }
        size_t size() const { return _data.size(); }

        void ReadLock()
        {
            ++_lockCount;
        }
        void ReadUnlock()
        {
            EXPECT_LT(_unlockCount, _lockCount);
            ++_unlockCount;
        }

        uint32_t LockCount() const { return _lockCount; }
        uint32_t UnlockCount() const { return _unlockCount; }

    private:
        std::list<uint8_t> _data;
        uint32_t _lockCount;
        uint32_t _unlockCount;
    };

    using LockCountingIterator = ::Thunder::Core::LockableIteratorType<LockCountingContainer, uint8_t>;

    template <typename T>
    void Validate(T& iterator, uint8_t index)
    {
        EXPECT_EQ(index, iterator.Index());
        if ((index > 0) && (index < 4)) {
            EXPECT_EQ(index, (*iterator)->Value());
            EXPECT_EQ(index, iterator.Current()->Value());
            EXPECT_EQ(index, iterator->Value());
        }
    }

    template <typename T>
    void ValidateMap(T& iterator, uint8_t index)
    {
        EXPECT_EQ(index, iterator.Index());
        if ((index > 0) && (index < 4)) {
            EXPECT_EQ(index, (*iterator)->Value());
            EXPECT_EQ(index, iterator.Current()->Value());
            EXPECT_EQ(index, iterator->Value());
            EXPECT_EQ(index, iterator.Key());
        }
    }

    TEST(Core_IIterator, IteratorType)
    {
        DataClass entry1(1);
        DataClass entry2(2);
        DataClass entry3(3);
        std::list<DataClass*> list{&entry1, &entry2, &entry3};
        DataIterator iterator(list);
        EXPECT_EQ(iterator.Count(), 3u);

        for (uint8_t i = 0; i <= 4; i++) {
            iterator.Reset(i);
            Validate<DataIterator>(iterator, i);
        }

        for (uint8_t i = 3; iterator.Previous(); i--)
            Validate<DataIterator>(iterator, i);

        for (uint8_t i = 1; iterator.Next(); i++)
            Validate<DataIterator>(iterator, i);
    }

    TEST(Core_IIterator, IteratorMapType)
    {
        DataClass entry1(1);
        DataClass entry2(2);
        DataClass entry3(3);
        std::map<uint8_t, DataClass*> map{{1, &entry1}, {2, &entry2}, {3, &entry3}};    
        DataMapIterator iterator(map);
        EXPECT_EQ(iterator.Count(), 3u);

        for (uint8_t i = 0; i <= 4; i++) {
            iterator.Reset(i);
            ValidateMap<DataMapIterator>(iterator, i);
        }

        for (uint8_t i = 3; iterator.Previous(); i--)
            ValidateMap<DataMapIterator>(iterator, i);

        for (uint8_t i = 1; iterator.Next(); i++)
            ValidateMap<DataMapIterator>(iterator, i);
    }

    TEST(Core_IIterator, LockableIteratorMoveConstruct)
    {
        LockCountingContainer container;
        {
            std::unique_ptr<LockCountingIterator> source(new LockCountingIterator(container));
            ASSERT_TRUE(source->Next());
            ASSERT_TRUE(source->Next());

            LockCountingIterator destination(std::move(*source));
            EXPECT_FALSE(source->IsValid());
            EXPECT_EQ(source->Count(), 0u);
            EXPECT_FALSE(destination.IsValid());
            EXPECT_EQ(destination.Index(), 0u);
            EXPECT_EQ(container.LockCount(), 1u);
            EXPECT_EQ(container.UnlockCount(), 0u);

            source.reset();
            EXPECT_EQ(container.UnlockCount(), 0u);
            ASSERT_TRUE(destination.Next());
            EXPECT_EQ(destination.Current(), 1u);
        }
        EXPECT_EQ(container.LockCount(), 1u);
        EXPECT_EQ(container.UnlockCount(), 1u);
    }

    TEST(Core_IIterator, LockableIteratorMoveAssignReleasesPreviousLock)
    {
        LockCountingContainer previous;
        LockCountingContainer transferred;
        {
            LockCountingIterator destination(previous);
            std::unique_ptr<LockCountingIterator> source(new LockCountingIterator(transferred));
            ASSERT_TRUE(destination.Next());
            ASSERT_TRUE(source->Next());
            ASSERT_TRUE(source->Next());

            destination = std::move(*source);
            EXPECT_EQ(previous.LockCount(), 1u);
            EXPECT_EQ(previous.UnlockCount(), 1u);
            EXPECT_EQ(transferred.LockCount(), 1u);
            EXPECT_EQ(transferred.UnlockCount(), 0u);
            EXPECT_FALSE(source->IsValid());
            EXPECT_EQ(source->Count(), 0u);
            EXPECT_FALSE(destination.IsValid());
            EXPECT_EQ(destination.Index(), 0u);

            source.reset();
            EXPECT_EQ(transferred.UnlockCount(), 0u);
            ASSERT_TRUE(destination.Next());
            EXPECT_EQ(destination.Current(), 1u);
        }
        EXPECT_EQ(previous.LockCount(), 1u);
        EXPECT_EQ(previous.UnlockCount(), 1u);
        EXPECT_EQ(transferred.LockCount(), 1u);
        EXPECT_EQ(transferred.UnlockCount(), 1u);
    }

    TEST(Core_IIterator, LockableIteratorMoveAssignSameContainer)
    {
        LockCountingContainer container;
        {
            LockCountingIterator destination(container);
            std::unique_ptr<LockCountingIterator> source(new LockCountingIterator(container));
            ASSERT_TRUE(source->Next());
            ASSERT_TRUE(source->Next());
            EXPECT_EQ(container.LockCount(), 2u);
            EXPECT_EQ(container.UnlockCount(), 0u);

            destination = std::move(*source);
            EXPECT_EQ(container.LockCount(), 2u);
            EXPECT_EQ(container.UnlockCount(), 1u);
            EXPECT_FALSE(source->IsValid());
            EXPECT_EQ(source->Count(), 0u);
            EXPECT_FALSE(destination.IsValid());
            EXPECT_EQ(destination.Index(), 0u);

            source.reset();
            EXPECT_EQ(container.UnlockCount(), 1u);
            ASSERT_TRUE(destination.Next());
            EXPECT_EQ(destination.Current(), 1u);
        }
        EXPECT_EQ(container.LockCount(), 2u);
        EXPECT_EQ(container.UnlockCount(), 2u);
    }

    TEST(Core_IIterator, LockableIteratorSelfMoveAssign)
    {
        LockCountingContainer container;
        {
            LockCountingIterator iterator(container);
            ASSERT_TRUE(iterator.Next());
            ASSERT_TRUE(iterator.Next());
            LockCountingIterator& alias = iterator;

            iterator = std::move(alias);
            EXPECT_EQ(container.LockCount(), 1u);
            EXPECT_EQ(container.UnlockCount(), 0u);
            EXPECT_TRUE(iterator.IsValid());
            EXPECT_EQ(iterator.Index(), 2u);
            EXPECT_EQ(iterator.Current(), 2u);
            ASSERT_TRUE(iterator.Next());
            EXPECT_EQ(iterator.Current(), 3u);
        }
        EXPECT_EQ(container.LockCount(), 1u);
        EXPECT_EQ(container.UnlockCount(), 1u);
    }

} // Core
} // Tests
} // Thunder

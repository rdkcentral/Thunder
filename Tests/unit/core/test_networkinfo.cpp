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

namespace Thunder {
namespace Tests {
namespace Core {

    TEST(test_ipv4addressiterator, simple_ipv4addressiterator)
    {
        ::Thunder::Core::AdapterIterator adapters;
        ::Thunder::Core::IPV4AddressIterator empty;
        ::Thunder::Core::IPNode resultAddress;
        string resultAdapter;
        bool addressFound = false;

        EXPECT_FALSE(empty.IsValid());
        EXPECT_EQ(empty.Count(), 0);

        // Adapter configuration requires an isolated, privileged integration
        // test and must not modify interfaces owned by the test host.
        while (adapters.Next() == true) {
            ::Thunder::Core::IPV4AddressIterator index(adapters.IPV4Addresses());
            const uint16_t expected = index.Count();
            uint16_t visited = 0;

            EXPECT_FALSE(index.IsValid());

            while (index.Next() == true) {
                const ::Thunder::Core::IPNode current(index.Address());

                EXPECT_EQ(current.Type(), ::Thunder::Core::NodeId::TYPE_IPV4);
                EXPECT_FALSE(current.HostAddress().empty());

                if ((addressFound == false) && (visited == 0)) {
                    resultAddress = current;
                    resultAdapter = adapters.Name();
                    addressFound = true;
                }
                visited++;
            }

            EXPECT_EQ(visited, expected);
            EXPECT_FALSE(index.IsValid());
        }

        if (addressFound == false) {
            ::Thunder::Core::Singleton::Dispose();
            GTEST_SKIP() << "No IPv4 address available on this machine";
        }

        ::Thunder::Core::AdapterIterator adapter(resultAdapter);
        ASSERT_TRUE(adapter.IsValid());

        ::Thunder::Core::IPV4AddressIterator source(adapter.IPV4Addresses());
        const uint16_t count = source.Count();
        ASSERT_TRUE(source.Next());

        // A moved-to iterator starts before the first address, the moved-from one is empty.
        ::Thunder::Core::IPV4AddressIterator ipv4addressiterator1;
        ipv4addressiterator1 = std::move(source);
        EXPECT_FALSE(source.IsValid());
        EXPECT_EQ(source.Count(), 0);
        EXPECT_FALSE(ipv4addressiterator1.IsValid());
        EXPECT_EQ(ipv4addressiterator1.Count(), count);
        EXPECT_TRUE(ipv4addressiterator1.Next());
        EXPECT_EQ(ipv4addressiterator1.Address(), resultAddress);

        ::Thunder::Core::IPV4AddressIterator ipv4addressiterator2(std::move(ipv4addressiterator1));
        EXPECT_FALSE(ipv4addressiterator1.IsValid());
        EXPECT_EQ(ipv4addressiterator1.Count(), 0);
        EXPECT_FALSE(ipv4addressiterator2.IsValid());
        EXPECT_EQ(ipv4addressiterator2.Count(), count);
        EXPECT_TRUE(ipv4addressiterator2.Next());
        EXPECT_EQ(ipv4addressiterator2.Address(), resultAddress);

        ipv4addressiterator2.Reset();
        EXPECT_FALSE(ipv4addressiterator2.IsValid());
        EXPECT_TRUE(ipv4addressiterator2.Next());
        EXPECT_EQ(ipv4addressiterator2.Address(), resultAddress);

        static_assert(std::is_copy_constructible<::Thunder::Core::IPV4AddressIterator>::value == false, "IPV4AddressIterator must not be copy constructible");
        static_assert(std::is_copy_assignable<::Thunder::Core::IPV4AddressIterator>::value == false, "IPV4AddressIterator must not be copy assignable");
        static_assert(std::is_copy_constructible<::Thunder::Core::AdapterIterator>::value == false, "AdapterIterator must not be copy constructible");
        static_assert(std::is_copy_assignable<::Thunder::Core::AdapterIterator>::value == false, "AdapterIterator must not be copy assignable");

        ::Thunder::Core::Singleton::Dispose();
    }

    TEST(test_adapteriterator, moved_from_is_empty)
    {
        ::Thunder::Core::AdapterIterator source;
        const uint16_t count = source.Count();

        if (count == 0) {
            GTEST_SKIP() << "No network adapters available on this machine";
        }

        ASSERT_TRUE(source.Next());

        ::Thunder::Core::AdapterIterator constructed(std::move(source));
        EXPECT_EQ(source.Count(), 0u);
        EXPECT_FALSE(source.IsValid());
        EXPECT_FALSE(source.Next());
        source.Reset();
        EXPECT_FALSE(source.Next());

        EXPECT_EQ(constructed.Count(), count);
        EXPECT_FALSE(constructed.IsValid());
        EXPECT_TRUE(constructed.Next());

        ::Thunder::Core::AdapterIterator assigned;
        assigned = std::move(constructed);
        EXPECT_EQ(constructed.Count(), 0u);
        EXPECT_FALSE(constructed.IsValid());
        EXPECT_FALSE(constructed.Next());

        EXPECT_EQ(assigned.Count(), count);
        EXPECT_FALSE(assigned.IsValid());
        EXPECT_TRUE(assigned.Next());

        // Moving a detached iterator keeps the destination detached.
        assigned = std::move(source);
        EXPECT_EQ(assigned.Count(), 0u);
        EXPECT_FALSE(assigned.Next());

        ::Thunder::Core::Singleton::Dispose();
    }

#if defined(__LINUX__)
    TEST(test_ipv4addressiterator, iterates_known_addresses)
    {
        const std::list<::Thunder::Core::IPNode> addresses {
            { ::Thunder::Core::NodeId("192.0.2.1"), 24 },
            { ::Thunder::Core::NodeId("198.51.100.2"), 25 }
        };
        ::Thunder::Core::IPV4AddressIterator iterator(addresses);

        EXPECT_EQ(iterator.Count(), addresses.size());
        for (const auto& expected : addresses) {
            ASSERT_TRUE(iterator.Next());
            EXPECT_EQ(iterator.Address(), expected);
            EXPECT_EQ(iterator.Address().Mask(), expected.Mask());
        }
        EXPECT_FALSE(iterator.Next());
        EXPECT_FALSE(iterator.IsValid());
    }
#endif

    TEST(test_ipv6addressiterator, simple_ipv6addressiterator)
    {
        ::Thunder::Core::AdapterIterator adapters;
        while (adapters.Next() == true) {
            ::Thunder::Core::IPV6AddressIterator index(adapters.IPV6Addresses());
            const uint16_t count = index.Count();
            EXPECT_STREQ(adapters.Name().c_str(),adapters.Name().c_str());
            while (index.Next() == true) {
                ::Thunder::Core::NodeId current(index.Address());
                if ((current.IsMulticast() == false) && (current.IsLocalInterface() == false)) {
                    EXPECT_STREQ(current.HostName().c_str(),current.HostName().c_str());
                    EXPECT_STREQ(current.HostAddress().c_str(),current.HostAddress().c_str());
                }
            }

            ::Thunder::Core::IPV6AddressIterator ipv6addressiterator1;
            ipv6addressiterator1 = std::move(index);
            EXPECT_EQ(index.Count(), 0);
            EXPECT_FALSE(index.IsValid());
            EXPECT_EQ(ipv6addressiterator1.Count(), count);
            EXPECT_FALSE(ipv6addressiterator1.IsValid());

            ::Thunder::Core::IPV6AddressIterator ipv6addressiterator2(std::move(ipv6addressiterator1));
            EXPECT_EQ(ipv6addressiterator1.Count(), 0);
            EXPECT_EQ(ipv6addressiterator2.Count(), count);
            EXPECT_FALSE(ipv6addressiterator2.IsValid());
        }

        ::Thunder::Core::Singleton::Dispose();
    }

    TEST(DISABLED_test_adapteriterator, simple_adapteriterator)
    {
        ::Thunder::Core::AdapterIterator adapter("eth0");
        ::Thunder::Core::AdapterIterator adapter3("test0");

        EXPECT_TRUE(adapter.IsUp());
        EXPECT_TRUE(adapter.IsRunning());
        adapter.Up(true);
        adapter.Up(false);

        EXPECT_EQ(adapter.Count(),adapter.Count());
        EXPECT_STREQ(adapter.Name().c_str(),adapter.Name().c_str());

        EXPECT_STREQ(adapter.MACAddress(':').c_str(),adapter.MACAddress(':').c_str());
        uint8_t buffer[32];
        adapter.MACAddress(buffer,32);

        ::Thunder::Core::Singleton::Dispose();
    }

    TEST(DISABLED_test_adapterobserver, simple_adapterobserver)
    {
        ::Thunder::Core::AdapterObserver::INotification* callback{ nullptr };
        ::Thunder::Core::AdapterObserver observer(callback);

        ::Thunder::Core::Singleton::Dispose();
    }

} // Core
} // Tests
} // Thunder

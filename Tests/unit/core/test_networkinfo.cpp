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
        ::Thunder::Core::IPV4AddressIterator result;
        bool addressFound = false;

        EXPECT_FALSE(result.IsValid());
        EXPECT_EQ(result.Count(), 0);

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

                if (addressFound == false) {
                    result = index;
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

        ::Thunder::Core::IPV4AddressIterator ipv4addressiterator1;
        ipv4addressiterator1 = result;
        ::Thunder::Core::IPV4AddressIterator ipv4addressiterator2(result);

        EXPECT_TRUE(ipv4addressiterator1.IsValid());
        if (ipv4addressiterator1.IsValid() == true) {
            EXPECT_EQ(ipv4addressiterator1.Address(), result.Address());
        }
        EXPECT_EQ(ipv4addressiterator2.Count(), result.Count());

        ipv4addressiterator1.Reset();
        EXPECT_FALSE(ipv4addressiterator1.IsValid());
        EXPECT_TRUE(ipv4addressiterator1.Next());
        if (ipv4addressiterator1.IsValid() == true) {
            EXPECT_EQ(ipv4addressiterator1.Address(), result.Address());
        }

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
        ::Thunder::Core::IPV6AddressIterator result;
        result.Next();
        while (adapters.Next() == true) {
            ::Thunder::Core::IPV6AddressIterator index(adapters.IPV6Addresses());
            EXPECT_EQ(index.Count(),index.Count());
            EXPECT_STREQ(adapters.Name().c_str(),adapters.Name().c_str());
            while (index.Next() == true) {
                ::Thunder::Core::NodeId current(index.Address());
                if ((current.IsMulticast() == false) && (current.IsLocalInterface() == false)) {
                    result = index;
                    EXPECT_STREQ(current.HostName().c_str(),current.HostName().c_str());
                    EXPECT_STREQ(current.HostAddress().c_str(),current.HostAddress().c_str());
                }
            }
        }
        ::Thunder::Core::IPV6AddressIterator ipv6addressiterator1;
        ipv6addressiterator1 = result;
        ::Thunder::Core::IPV6AddressIterator ipv6addressiterator2(result);
        ipv6addressiterator1.Reset();

        ::Thunder::Core::Singleton::Dispose();
    }

    TEST(DISABLED_test_adapteriterator, simple_adapteriterator)
    {
        ::Thunder::Core::AdapterIterator adapter("eth0");
        ::Thunder::Core::AdapterIterator adapter1 = adapter;
        ::Thunder::Core::AdapterIterator adapter2(adapter);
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

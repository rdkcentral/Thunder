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

    

    TEST(Core_NodeId, simpleSet)
    {
        ::Thunder::Core::NodeId nodeId("localhost:80");

        std::cout << "Hostname:           " << nodeId.HostName() << std::endl;
        std::cout << "Type:               " << nodeId.Type() << std::endl;
        std::cout << "PortNumber:         " << nodeId.PortNumber() << std::endl;
        std::cout << "IsValid:            " << nodeId.IsValid() << std::endl;
        std::cout << "Size:               " << nodeId.Size() << std::endl;
        std::cout << "HostAddress:        " << nodeId.HostAddress() << std::endl;
        std::cout << "QualifiedName:      " << nodeId.QualifiedName() << std::endl;
        std::cout << "IsLocalInterface:   " << nodeId.IsLocalInterface() << std::endl;
        std::cout << "IsAnyInterface:     " << nodeId.IsAnyInterface() << std::endl;
        std::cout << "IsMulticast:        " << nodeId.IsMulticast() << std::endl;
        std::cout << "DefaultMask:        " << static_cast<int>(nodeId.DefaultMask()) << std::endl;
    }

    TEST(Core_NodeId, endpointIdentity)
    {
        EXPECT_TRUE(::Thunder::Core::NodeId("localhost", 443).IsNamed());
        EXPECT_TRUE(::Thunder::Core::NodeId("123", 443).IsNamed());
        EXPECT_FALSE(::Thunder::Core::NodeId("127.0.0.1", 443).IsNamed());
        EXPECT_FALSE(::Thunder::Core::NodeId("127.0.0.1:443").IsNamed());
        EXPECT_FALSE(::Thunder::Core::NodeId("[::1]:443").IsNamed());

        ::Thunder::Core::NodeId address("127.0.0.1", 443);
        address.HostName();
        EXPECT_FALSE(address.IsNamed());

        const ::Thunder::Core::NodeId copy(address);
        EXPECT_FALSE(copy.IsNamed());

        ::Thunder::Core::NodeId assigned;
        assigned = ::Thunder::Core::NodeId("localhost", 443);
        EXPECT_TRUE(assigned.IsNamed());

        EXPECT_FALSE(::Thunder::Core::NodeId("127.0.0.1", 443).AnyInterface().IsNamed());
        EXPECT_FALSE(::Thunder::Core::NodeId("::1", 443).AnyInterface().IsNamed());
    }

    TEST(Core_NodeId, loopbackInterfaces)
    {
        EXPECT_TRUE(::Thunder::Core::NodeId("127.0.0.1").IsLocalInterface());
        EXPECT_TRUE(::Thunder::Core::NodeId("127.255.255.254").IsLocalInterface());
        EXPECT_FALSE(::Thunder::Core::NodeId("126.255.255.254").IsLocalInterface());
        EXPECT_TRUE(::Thunder::Core::NodeId("::1", ::Thunder::Core::NodeId::TYPE_IPV6).IsLocalInterface());
        EXPECT_FALSE(::Thunder::Core::NodeId("2001:db8::1", ::Thunder::Core::NodeId::TYPE_IPV6).IsLocalInterface());
        EXPECT_TRUE(::Thunder::Core::NodeId("::ffff:127.0.0.1", ::Thunder::Core::NodeId::TYPE_IPV6).IsLocalInterface());
        EXPECT_FALSE(::Thunder::Core::NodeId("::ffff:10.0.0.1", ::Thunder::Core::NodeId::TYPE_IPV6).IsLocalInterface());
    }

} // Core
} // Tests
} // Thunder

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

#ifndef __COM_PROCESSLAUNCH_H
#define __COM_PROCESSLAUNCH_H

#include <atomic>
#include "Module.h"


#include "Administrator.h"
#include "ICOM.h"

#include "IUnknown.h"
#include "Ids.h"


#ifdef PROCESSCONTAINERS_ENABLED
#include <processcontainers/processcontainers.h>
#endif

#if defined(WARNING_REPORTING_ENABLED)
#include <warningreporting/WarningReportingUnit.h>
#endif

#include "IteratorType.h"

namespace Thunder {
namespace RPC {


    class EXTERNAL Object {
    public:
        enum class HostType {
            LOCAL,
            DISTRIBUTED,
            CONTAINER
        };

        class EXTERNAL Environment  : public RPC::Environment {
        public:
            static constexpr const TCHAR EnvironmentSeparator = _T('=');

            Environment (const string& keyValue, const RPC::Environment::scope scoping) {
                RPC::Environment::Scope = scoping;
                RPC::Environment::Key.clear();
                RPC::Environment::Value.clear();

                size_t start = keyValue.find_first_of(EnvironmentSeparator);
                if ((start != string::npos) && (start < keyValue.length())) {
                    string key = keyValue.substr(0, start);
                    string value = keyValue.substr(start + 1);

                    if ((key.empty() != true) && (value.empty() != true) && (value.length() > 2) &&
                        ((value.at(0) == '\'') && (value.at(value.length() - 1) == '\''))) {
                        RPC::Environment::Key = std::move(key);
                        RPC::Environment::Value = value.substr(1, value.length() - 2);

                        start = 0;
                        // Remove all escaping
                        while ( (start = RPC::Environment::Value.find_first_of('\'', start)) != string::npos ) {
                           if ( (start > 0) && (RPC::Environment::Value[start-1] == '\\') ) {
                               if ( (start < 3) || (RPC::Environment::Value[start-2] != '\\') || (RPC::Environment::Value[start-3] != '\\') ) {
                                   // We escaped the single quote (\'), so unescape it.. (')
                                   RPC::Environment::Value.erase(start-1, 1);
                               }
                               else {
                                   // We escaped the escaped quote (\\\'), so unescape it.. (\')
                                   RPC::Environment::Value.erase(start-2, 2);
                                   start -= 1;
                               }
                           }
                           else {
                               // Jump the quote, move on to the next
                               start += 1;
                           }
                        }
                    }
                }
            }
            Environment (const RPC::Environment& info) {
                RPC::Environment::Key = info.Key;
                RPC::Environment::Value = info.Value;
                RPC::Environment::Scope = info.Scope;
            }
            Environment (const string& key, const string& value, const RPC::Environment::scope scoping) {
                RPC::Environment::Key = key;
                RPC::Environment::Value = value;
                RPC::Environment::Scope = scoping;
            }
            Environment(Environment&& move) noexcept {
                RPC::Environment::Key = std::move(move.RPC::Environment::Key);
                RPC::Environment::Value = std::move(move.RPC::Environment::Value);
                RPC::Environment::Scope = std::move(move.RPC::Environment::Scope);
            }
            Environment(const Environment& copy) {
                RPC::Environment::Key = copy.Key();
                RPC::Environment::Value = copy.Value();
                RPC::Environment::Scope = copy.Scope();
            }
            ~Environment() = default;

            Environment& operator= (Environment&& move) noexcept {
                RPC::Environment::Key = std::move(move.RPC::Environment::Key);
                RPC::Environment::Value = std::move(move.RPC::Environment::Value);
                RPC::Environment::Scope = std::move(move.RPC::Environment::Scope);
                return (*this);
            }
            Environment& operator= (const Environment& copy) {
                RPC::Environment::Key = copy.Key();
                RPC::Environment::Value = copy.Value();
                RPC::Environment::Scope = copy.Scope();
                return (*this);
            }
 
        public:
            const string& Key() const {
                return (RPC::Environment::Key);
            }
            const string& Value() const {
                return (RPC::Environment::Value);
            }
            RPC::Environment::scope Scope() const {
                return (RPC::Environment::Scope);
            }
            string KeyValue() const {
                string result = RPC::Environment::Key + EnvironmentSeparator + '\'';
                size_t start  = result.length();;
                result += RPC::Environment::Value;

                // Now see if we need to escape the quotes in the string..
                while ( (start = result.find_first_of('\'', start)) != string::npos ) {
                    if ((start == 0) || (result[start-1] != '\\')) {
                        // We need to escape the quote
                        result.insert(start, 1, '\\');
                        start += 2;
                    }
                    else {
                        // We are escaping an escaped quote
                        result.insert(start, 2, '\\');
                        start += 3;
                    }
                }
                result += '\'';
                return (result);
            }
        };

        Object()
            : _locator()
            , _className()
            , _callsign()
            , _interface(~0)
            , _version(~0)
            , _user()
            , _group()
            , _threads()
            , _priority()
            , _type(HostType::LOCAL)
            , _systemRootPath()
            , _remoteAddress()
            , _configuration()
            , _environments()
        {
        }
        Object(const Object& copy)
            : _locator(copy._locator)
            , _className(copy._className)
            , _callsign(copy._callsign)
            , _interface(copy._interface)
            , _version(copy._version)
            , _user(copy._user)
            , _group(copy._group)
            , _threads(copy._threads)
            , _priority(copy._priority)
            , _type(copy._type)
            , _systemRootPath(copy._systemRootPath)
            , _remoteAddress(copy._remoteAddress)
            , _configuration(copy._configuration)
            , _environments(copy._environments)
        {
        }
        Object(Object&& move) noexcept
            : _locator(std::move(move._locator))
            , _className(std::move(move._className))
            , _callsign(std::move(move._callsign))
            , _interface(std::move(move._interface))
            , _version(std::move(move._version))
            , _user(std::move(move._user))
            , _group(std::move(move._group))
            , _threads(std::move(move._threads))
            , _priority(std::move(move._priority))
            , _type(std::move(move._type))
            , _systemRootPath(std::move(move._systemRootPath))
            , _remoteAddress(std::move(move._remoteAddress))
            , _configuration(std::move(move._configuration))
            , _environments(std::move(move._environments))
        {
        }
        Object(const string& locator,
            const string& className,
            const string& callsign,
            const uint32_t interface,
            const uint32_t version,
            const string& user,
            const string& group,
            const uint8_t threads,
            const int8_t priority,
            const HostType type,
            const string& systemRootPath,
            const string& remoteAddress,
            const string& configuration,
            std::vector<Environment>&& environments)
            : _locator(locator)
            , _className(className)
            , _callsign(callsign)
            , _interface(interface)
            , _version(version)
            , _user(user)
            , _group(group)
            , _threads(threads)
            , _priority(priority)
            , _type(type)
            , _systemRootPath(systemRootPath)
            , _remoteAddress(remoteAddress)
            , _configuration(configuration)
            , _environments(std::move(environments))
        {
        }
        ~Object() = default;

        Object& operator=(const Object& RHS)
        {
            if (this != &RHS) {
                _locator = RHS._locator;
                _className = RHS._className;
                _callsign = RHS._callsign;
                _interface = RHS._interface;
                _version = RHS._version;
                _user = RHS._user;
                _group = RHS._group;
                _threads = RHS._threads;
                _priority = RHS._priority;
                _systemRootPath = RHS._systemRootPath;
                _type = RHS._type;
                _remoteAddress = RHS._remoteAddress;
                _configuration = RHS._configuration;
                _environments = RHS._environments;
            }

            return (*this);
        }

        Object& operator=(Object&& move) noexcept
        {
            if (this != &move) {
                _locator = std::move(move._locator);
                _className = std::move(move._className);
                _callsign = std::move(move._callsign);
                _interface = move._interface;
                _version = move._version;
                _user = std::move(move._user);
                _group = std::move(move._group);
                _threads= move._threads;
                _priority = move._priority;
                _type = std::move(move._type);
                _systemRootPath = std::move(move._systemRootPath);
                _remoteAddress = std::move(move._remoteAddress);
                _configuration = std::move(move._configuration);
                _environments = std::move(move._environments);

                move._interface = ~0;
                move._version = ~0;
                move._threads = 0;
                move._priority = 0;
            }
            return (*this);
        }

    public:
        inline const string& Locator() const
        {
            return (_locator);
        }
        inline const string& ClassName() const
        {
            return (_className);
        }
        inline const string& Callsign() const
        {
            return (_callsign);
        }
        inline uint32_t Interface() const
        {
            return (_interface);
        }
        inline uint32_t Version() const
        {
            return (_version);
        }
        inline const string& User() const
        {
            return (_user);
        }
        inline const string& Group() const
        {
            return (_group);
        }
        inline uint8_t Threads() const
        {
            return (_threads);
        }
        inline int8_t Priority() const
        {
            return (_priority);
        }
        inline HostType Type() const
        {
            return (_type);
        }
        inline const string& SystemRootPath() const
        {
            return (_systemRootPath);
        }
        inline const Core::NodeId RemoteAddress() const
        {
            return (Core::NodeId(_remoteAddress.c_str()));
        }
        inline const string& Configuration() const
        {
            return (_configuration);
        }
        inline const std::vector<Environment>& Environments() const
        {
            return (_environments);
        }
        inline void Environments(std::vector<Environment>&& environments) {
            _environments = std::move(environments);
        }

    private:
        string _locator;
        string _className;
        string _callsign;
        uint32_t _interface;
        uint32_t _version;
        string _user;
        string _group;
        uint8_t _threads;
        int8_t _priority;
        HostType _type;
        string _systemRootPath;
        string _remoteAddress;
        string _configuration;
        std::vector<Environment> _environments;
    };

    class EXTERNAL Config {
    public:
        Config& operator=(Config&&) = delete;
        Config& operator=(const Config&) = delete;

    public:
        Config()
            : _connector()
            , _hostApplication()
            , _persistent()
            , _system()
            , _data()
            , _volatile()
            , _application()
            , _proxyStub()
            , _postMortem()
            , _linker()
        {
        }
        Config(
            const string& connector,
            const string& hostApplication,
            const string& persistentPath,
            const string& systemPath,
            const string& extensionPath,
            const string& dataPath,
            const string& volatilePath,
            const string& applicationPath,
            const string& proxyStubPath,
            const string& postMortem,
            const std::vector<string>& linker)
            : _connector(connector)
            , _hostApplication(hostApplication)
            , _persistent(persistentPath)
            , _system(systemPath)
            , _extension(extensionPath)
            , _data(dataPath)
            , _volatile(volatilePath)
            , _application(applicationPath)
            , _proxyStub(proxyStubPath)
            , _postMortem(postMortem)
            , _linker(linker)
        {
        }
        Config(const Config& copy)
            : _connector(copy._connector)
            , _hostApplication(copy._hostApplication)
            , _persistent(copy._persistent)
            , _system(copy._system)
            , _extension(copy._extension)
            , _data(copy._data)
            , _volatile(copy._volatile)
            , _application(copy._application)
            , _proxyStub(copy._proxyStub)
            , _postMortem(copy._postMortem)
            , _linker(copy._linker)
        {
        }
        Config(Config&& move) noexcept
            : _connector(std::move(move._connector))
            , _hostApplication(std::move(move._hostApplication))
            , _persistent(std::move(move._persistent))
            , _system(std::move(move._system))
            , _extension(std::move(move._extension))
            , _data(std::move(move._data))
            , _volatile(std::move(move._volatile))
            , _application(std::move(move._application))
            , _proxyStub(std::move(move._proxyStub))
            , _postMortem(std::move(move._postMortem))
            , _linker(std::move(move._linker))
        {
        }
        ~Config()
        {
        }

    public:
        inline const string& Connector() const
        {
            return (_connector);
        }
        inline const string& HostApplication() const
        {
            return (_hostApplication);
        }
        inline const string& PersistentPath() const
        {
            return (_persistent);
        }
        inline const string& SystemPath() const
        {
            return (_system);
        }
        inline const string& ExtensionPath() const
        {
            return (_extension);
        }
        inline const string& DataPath() const
        {
            return (_data);
        }
        inline const string& VolatilePath() const
        {
            return (_volatile);
        }
        inline const string& ApplicationPath() const
        {
            return (_application);
        }
        inline const string& ProxyStubPath() const
        {
            return (_proxyStub);
        }
        inline const string& PostMortemPath() const
        {
            return (_postMortem);
        }
        inline const std::vector<string>& LinkerPaths() const
        {
            return (_linker);
        }

    private:
        string _connector;
        string _hostApplication;
        string _persistent;
        string _system;
        string _extension;
        string _data;
        string _volatile;
        string _application;
        string _proxyStub;
        string _postMortem;
        std::vector<string> _linker;
    };

    struct EXTERNAL IMonitorableProcess : public virtual Core::IUnknown {
        enum { ID = ID_MONITORABLE_PROCESS };

        ~IMonitorableProcess() override = default;

        virtual string Callsign() const = 0;
        // Process id (as seen by this process) of the process hosting the connection, i.e. the parent of any
        // process it spawns itself. For local processes this equals IRemoteConnection::RemoteId().
        virtual Core::instance_id ParentPID() const = 0;
    };

    class EXTERNAL InvokeHandler : public Core::IIPCServer {
    public:
        InvokeHandler(InvokeHandler&&) = delete;
        InvokeHandler(const InvokeHandler&) = delete;
        InvokeHandler& operator=(InvokeHandler&&) = delete;
        InvokeHandler& operator=(const InvokeHandler&) = delete;

        InvokeHandler() = default;
        ~InvokeHandler() override = default;

    public:
        void Procedure(Core::IPCChannel& channel, Core::ProxyType<Core::IIPC>& data) override
        {
            Core::ProxyType<Core::IPCChannel> proxyChannel(channel);
            Job::Invoke(proxyChannel, data);
        }
    };

    class EXTERNAL Communicator {
    private:
        class RemoteConnectionMap;

    public:
        class EXTERNAL ChannelLink {
        public:
            ChannelLink() = delete;
            ChannelLink(ChannelLink&&) = delete;
            ChannelLink(const ChannelLink&) = delete;
            ChannelLink& operator=(ChannelLink&&) = delete;
            ChannelLink& operator=(const ChannelLink&) = delete;

            ChannelLink(Core::IPCChannelType<Core::SocketPort, ChannelLink>* channel)
                : _channel(channel->Source())
                , _connectionMap(nullptr)
                , _connectionId(0)
                , _remoteProcessId(0)
            {
                // We are a composit of the Channel, no need (and do not for cyclic references) not maintain a reference...
                ASSERT(channel != nullptr);
            }
            ~ChannelLink() = default;

        public:
            inline void Link(RemoteConnectionMap& connectionMap, const uint32_t connectionId, const uint32_t remoteProcessId)
            {
                _connectionMap = &connectionMap;
                _connectionId = connectionId;
                _remoteProcessId = remoteProcessId;
            }
            inline void StateChange()
            {
                // If the connection closes, we need to clean up....
                if ((_channel.IsOpen() == false) && (_connectionMap != nullptr)) {
                    _connectionMap->Closed(_connectionId);
                }
            }
            inline bool IsRegistered() const
            {
                return (_connectionMap != nullptr);
            }
            // Channel id: identifies the socket this channel runs over.
            inline uint32_t Id() const
            {
                return (_channel.Descriptor());
            }
            inline string Origin() const {
                return (_connectionMap->Origin());
            }
            // Connection id: the IRemoteConnection::Id() of the connection this channel is linked to.
            inline uint32_t ConnectionId() const {
                return (_connectionId);
            }
            // Process id of the remote side: the IRemoteConnection::RemoteId() of the connection this channel is linked to.
            inline uint32_t RemoteProcessId() const {
                return (_remoteProcessId.load());
            }
            inline void RemoteProcessId(const uint32_t remoteProcessId) {
                _remoteProcessId.store(remoteProcessId);
            }
            void Disconnect();

        private:
            // Non ref-counted reference to our parent, of which we are a composit :-)
            Core::SocketPort& _channel;
            RemoteConnectionMap* _connectionMap;
            uint32_t _connectionId;
            std::atomic<uint32_t> _remoteProcessId;
        };
        using Client = Core::IPCChannelServerType<ChannelLink, true>::Client;

        class EXTERNAL Process {
        public:
            Process() = delete;
            Process(Process&&) = delete;
            Process(const Process&) = delete;
            Process& operator=(Process&&) = delete;
            Process& operator=(const Process&) = delete;

            Process(const uint32_t connectionId, const Config& config, const Object& instance)
                : _options(config.HostApplication())
                , _id(0)
            {
                ASSERT(instance.Locator().empty() == false);
                ASSERT(instance.ClassName().empty() == false);
                ASSERT(config.Connector().empty() == false);

                _options.Add(_T("-l")).Add(instance.Locator());
                _options.Add(_T("-c")).Add(instance.ClassName());
                _options.Add(_T("-C")).Add(instance.Callsign());
                _options.Add(_T("-r")).Add(config.Connector());
                _options.Add(_T("-i")).Add(Core::NumberType<uint32_t>(instance.Interface()).Text());
                _options.Add(_T("-x")).Add(Core::NumberType<uint32_t>(connectionId).Text());

                if (instance.Version() != static_cast<uint32_t>(~0)) {
                    _options.Add(_T("-V")).Add(Core::NumberType<uint32_t>(instance.Version()).Text());
                }
                if (instance.User().empty() == false) {
                    _options.Add(_T("-u")).Add(instance.User());
                }
                if (instance.Group().empty() == false) {
                    _options.Add(_T("-g")).Add(instance.Group());
                }
                if (config.PersistentPath().empty() == false) {
                    _options.Add(_T("-p")).Add('"' + config.PersistentPath() + '"');
                }
                if (config.SystemPath().empty() == false) {
                    _options.Add(_T("-s")).Add('"' + config.SystemPath() + '"');
                }
                if (config.ExtensionPath().empty() == false) {
                    _options.Add(_T("-X")).Add('"' + config.ExtensionPath() + '"');
                }
                if (config.DataPath().empty() == false) {
                    _options.Add(_T("-d")).Add('"' + config.DataPath() + '"');
                }
                if (config.ApplicationPath().empty() == false) {
                    _options.Add(_T("-a")).Add('"' + config.ApplicationPath() + '"');
                }
                if (config.VolatilePath().empty() == false) {
                    _options.Add(_T("-v")).Add('"' + config.VolatilePath() + '"');
                }
                for (auto const& path : config.LinkerPaths()) {
                    _options.Add(_T("-f")).Add('"' + path + '"');
                }
                if (config.ProxyStubPath().empty() == false) {
                    _options.Add(_T("-m")).Add('"' + config.ProxyStubPath() + '"');
                }
                if (config.PostMortemPath().empty() == false) {
                    _options.Add(_T("-P")).Add('"' + config.PostMortemPath() + '"');
                }
                if (instance.SystemRootPath().empty() == false) {
                    _systemRootPath = instance.SystemRootPath();
                    _options.Add(_T("-S")).Add('"' + instance.SystemRootPath() + '"');
                }
                if (instance.Threads() > 1) {
                    _options.Add(_T("-t")).Add(Core::NumberType<uint8_t>(instance.Threads()).Text());
                }
                for (auto const& environment : instance.Environments()) {
                    _options.Add(environment.Scope() == RPC::Environment::scope::GLOBAL ? _T("-E") : _T("-e")).Add(environment.KeyValue());
                }
                _priority = instance.Priority();
            }
            const string& Command() const
            {
                return (_options.Command());
            }
            Core::Process::Options::Iterator Options() const
            {
                return (_options.Get());
            }
            uint32_t Launch(uint32_t& pid)
            {
                string oldLDLibraryPaths;
                _ldLibLock.Lock();
                if (_systemRootPath.empty() == false) {

                    string newLDLibraryPaths;
                    Core::SystemInfo::GetEnvironment(_T("LD_LIBRARY_PATH"), oldLDLibraryPaths);

                    PopulateLDLibraryPaths(oldLDLibraryPaths, newLDLibraryPaths);

                    Core::SystemInfo::SetEnvironment(_T("LD_LIBRARY_PATH"), newLDLibraryPaths, true);
                    TRACE_L1("Populated New LD_LIBRARY_PATH : %s", newLDLibraryPaths.c_str());
                }

                // Start the external process launch..
                Core::Process fork(false);

                uint32_t result = fork.Launch(_options, &pid);
                _id = pid;

                //restore the original value
                if (_systemRootPath.empty() == false) {
                    Core::SystemInfo::SetEnvironment(_T("LD_LIBRARY_PATH"), oldLDLibraryPaths, true);

                }
                _ldLibLock.Unlock();

                if ((result == Core::ERROR_NONE) && (_priority != 0)) {
                    Core::ProcessInfo newProcess(pid);
                    newProcess.Priority(newProcess.Priority() + _priority);
                }

                return (result);
            }
            pid_t Id() const {
                return(_id);
            }

        private:
            const std::vector<string>& DynamicLoaderPaths() const;
            void PopulateLDLibraryPaths(const string& oldLDLibraryPaths, string& newLDLibraryPaths) const {
                // Read currently added LD_LIBRARY_PATH to prefix with _systemRootPath
                if (oldLDLibraryPaths.empty() != true) {
                    size_t start = 0;
                    size_t end = oldLDLibraryPaths.find(':');
                    do {
                        newLDLibraryPaths += _systemRootPath;
                        newLDLibraryPaths += oldLDLibraryPaths.substr(start,
                            ((end != string::npos) ? (end - start + 1) : end));
                        start = end;
                        if (end != string::npos) {
                            start++;
                            end = oldLDLibraryPaths.find(':', start);
                        }
                    } while (start != string::npos);
                }

                const std::vector<string>& loaderPaths = DynamicLoaderPaths();
                for (const auto& loaderPath : loaderPaths) {
                    newLDLibraryPaths += (newLDLibraryPaths.empty() != true) ? ":" : "";
                    newLDLibraryPaths += _systemRootPath + loaderPath;
                }
            }

        private:
            Core::Process::Options _options;
            int8_t _priority;
            string _systemRootPath;
            pid_t _id;
            static Core::CriticalSection _ldLibLock;
        };
        class EXTERNAL RemoteConnection : public IRemoteConnection {
        private:
            friend class RemoteConnectionMap;

            RemoteConnection(RemoteConnection&&) = delete;
            RemoteConnection(const RemoteConnection&) = delete;
            RemoteConnection& operator=(RemoteConnection&&) = delete;
            RemoteConnection& operator=(const RemoteConnection&) = delete;

        protected:
            RemoteConnection()
                : _channel()
                , _connectionId(_nextConnectionId++)
                , _reportedProcessId(0) {
            }
            RemoteConnection(Core::ProxyType<Client>& channel, const uint32_t reportedProcessId)
                : _channel(channel)
                , _connectionId(_nextConnectionId++)
                , _reportedProcessId(reportedProcessId) {
            }

        public:
            ~RemoteConnection() override = default;

        public:
            uint32_t Id() const override;
            uint32_t RemoteId() const override;
            void* Acquire(const uint32_t waitTime, const string& className, const uint32_t interfaceId, const uint32_t version) override;
            void Terminate() override;
            void PostMortem() override {
                // This is really something that needs to be done by the specific implementations.
            }
            uint32_t Launch() override {
                return (Core::ERROR_UNAVAILABLE);
            }
            inline bool IsOperational() const
            {
                return (_channel.IsValid() == true);
            }
            const Core::NodeId& RemoteNode() const {
                return(_channel->Source().RemoteNode());
            }
            inline Core::ProxyType<Core::IPCChannel> Channel()
            {
                ASSERT(_channel.IsValid() == true);

                return (Core::ProxyType<Core::IPCChannel>(_channel));
            }
            void Open(Core::ProxyType<Client>& channel, const uint32_t reportedProcessId)
            {
                ASSERT(_channel.IsValid() == false);

                // Seems we received an interface from the otherside. Prepare the actual stub around it.
                TRACE_L1("Link announced. All up and running %d, has announced itself.", Id());

                _channel = channel;
                _reportedProcessId = reportedProcessId;
            }
            void Close()
            {
                if (_channel.IsValid() == true) {
                    _channel->Source().Close(0);
                }
            }

            BEGIN_INTERFACE_MAP(RemoteConnection)
                INTERFACE_ENTRY(IRemoteConnection)
            END_INTERFACE_MAP

        private:
            Core::ProxyType<Core::IPCChannelType<Core::SocketPort, ChannelLink>> _channel;
            // Unique (per Thunder instance) id of this connection, handed to a spawned process (-x) so it can identify
            // itself when it announces, see IRemoteConnection::Id().
            uint32_t _connectionId;
            // Process id of the remote side as reported by the remote side (so valid in its namespace), see
            // IRemoteConnection::RemoteId(). Spawned processes override RemoteId() with the pid known on this side.
            uint32_t _reportedProcessId;
            static std::atomic<uint32_t> _nextConnectionId;
        };

    private:
        friend class ProcessShutdown;

        class MonitorableProcess : public RemoteConnection, public IMonitorableProcess {
        public:
            MonitorableProcess() = delete;
            MonitorableProcess(MonitorableProcess&&) = delete;
            MonitorableProcess(const MonitorableProcess&) = delete;
            MonitorableProcess& operator=(MonitorableProcess&&) = delete;
            MonitorableProcess& operator=(const MonitorableProcess&) = delete;

            MonitorableProcess(const string& callsign, RemoteConnectionMap& parent)
                : RemoteConnection()
                , IMonitorableProcess()
                , _parent(parent)
                , _callsign(callsign)
                , _cycle(0)
                , _time(0) {
            }
            ~MonitorableProcess() override = default;

        public:
            inline bool IsTerminated() const {
                return (_cycle == static_cast<uint8_t>(~0));
            }
            inline bool operator== (const RemoteConnectionMap& parent) const {
                return (&parent == &_parent);
            }
            inline bool operator!= (const RemoteConnectionMap& parent) const {
                return (&parent != &_parent);
            }
            inline string Callsign() const override {
                return (_callsign);
            }
            inline uint8_t Cycle() const {
                return (_cycle);
            }
            inline const uint64_t& Time() const {
                return (_time);
            }
            inline void Destruct() {
                // Unconditionally KILL !!!
                while (EndProcess() != 0) {
                    ++_cycle;
                    ::SleepMs(1);
                }
                _cycle = ~0;
                _parent.Terminated(this);
            }
            inline bool Destruct(uint64_t& timeSlot) {

                if (_time <= timeSlot) {
                    uint32_t delay = EndProcess();

                    if (delay == 0) {
                        _cycle = ~0;
                        _parent.Terminated(this);
                    }
                    else {
                        timeSlot = Core::Time::Now().Ticks();
                        _time = timeSlot + (delay * 1000 * Core::Time::TicksPerMillisecond);
                        ++_cycle;
                    }
                }

                return (IsTerminated());
            }

            BEGIN_INTERFACE_MAP(MonitorableProcess)
                INTERFACE_ENTRY(IRemoteConnection)
                INTERFACE_ENTRY(IMonitorableProcess)
            END_INTERFACE_MAP

        private:
            // Should return 0 if no more iterations are needed.
            virtual uint32_t EndProcess() = 0;

        private:
            RemoteConnectionMap& _parent;
            const string _callsign;
            uint8_t _cycle;
            uint64_t _time; // in Seconds
        };
        class LocalProcess : public MonitorableProcess {
        public:
            friend Core::ServiceType<LocalProcess>;

            LocalProcess() = delete;
            LocalProcess(LocalProcess&&) = delete;
            LocalProcess(const LocalProcess&) = delete;
            LocalProcess& operator=(LocalProcess&&) = delete;
            LocalProcess& operator=(const LocalProcess&) = delete;

            LocalProcess(const Config& config, const Object& instance, RemoteConnectionMap& parent)
                : MonitorableProcess(instance.Callsign(), parent)
                , _process(RemoteConnection::Id(), config, instance)
            {
            }
            ~LocalProcess() override = default;

        public:
            uint32_t Launch() override
            {
                uint32_t pid = 0;
                return (_process.Launch(pid));
            }
            const string& Command() const
            {
                return (_process.Command());
            }
            Core::Process::Options::Iterator Options() const
            {
                return (_process.Options());
            }
            Core::instance_id ParentPID() const override {
                return (static_cast<Core::instance_id>(_process.Id()));
            }
            uint32_t EndProcess() override {
                uint32_t nextinterval = 0;
                Core::Process process(false, _process.Id());

                if (process.IsActive() != false) {
                    switch (Cycle()) {
                    case 0:
                        process.Kill(false);
                        nextinterval = Communicator::SoftKillCheckWaitTime();
                        break;
                    default:
                        process.Kill(true);
                        nextinterval = Communicator::HardKillCheckWaitTime();
                        break;
                    }
                }
                return nextinterval;
            }

            void PostMortem() override;
            void Terminate() override;
            uint32_t RemoteId() const override;

            BEGIN_INTERFACE_MAP(LocalProcess)
                INTERFACE_ENTRY(IRemoteConnection)
                INTERFACE_ENTRY(IMonitorableProcess)
            END_INTERFACE_MAP

        private:
            Process _process;
        };

#ifdef PROCESSCONTAINERS_ENABLED
        class EXTERNAL ContainerProcess : public MonitorableProcess {
        private:
            class ContainerConfig : public Core::JSON::Container {
            public:
                ContainerConfig(ContainerConfig&&) = delete;
                ContainerConfig(const ContainerConfig&) = delete;
                ContainerConfig& operator=(ContainerConfig&&) = delete;
                ContainerConfig& operator=(const ContainerConfig&) = delete;

                ContainerConfig()
                    : Core::JSON::Container()
                    , ContainerType(ProcessContainers::IContainer::DEFAULT)
#ifdef __DEBUG__
                    , ContainerPath()
#endif
                {
                    Add(_T("containertype"), &ContainerType);
#ifdef __DEBUG__
                    Add(_T("containerpath"), &ContainerPath);
#endif
                }
                ~ContainerConfig() = default;

            public:
                Core::JSON::EnumType<ProcessContainers::IContainer::containertype> ContainerType;

#ifdef __DEBUG__
                Core::JSON::String ContainerPath;
#endif
            };

        public:
            friend Core::ServiceType<ContainerProcess>;

            ContainerProcess(ContainerProcess&&) = delete;
            ContainerProcess(const ContainerProcess&) = delete;
            ContainerProcess& operator=(ContainerProcess&&) = delete;
            ContainerProcess& operator=(const ContainerProcess&) = delete;

            ContainerProcess(const Config& baseConfig, const Object& instance, RemoteConnectionMap& parent)
                : MonitorableProcess(instance.Callsign(), parent)
                , _process(RemoteConnection::Id(), baseConfig, instance)
            {
                ContainerConfig config;

                // Fetch container type
                Core::OptionalType<Core::JSON::Error> error;
                config.FromString(instance.Configuration(), error);

                if (error.IsSet() == true) {
                    TRACE_L1("Invalid process container configuration");
                }
                else {
                    std::vector<string> searchPaths;

    #ifdef __DEBUG__
                    if (config.ContainerPath.IsSet() == true) {
                        searchPaths.push_back(config.ContainerPath.Value());
                    }
    #endif

                    searchPaths.push_back(baseConfig.VolatilePath());
                    searchPaths.push_back(baseConfig.PersistentPath());
                    searchPaths.push_back(baseConfig.DataPath());

                    Core::IteratorType<std::vector<string>, const string> searchPathsIt(searchPaths);

                    const string volatilePath(Core::Directory::Normalize(baseConfig.VolatilePath() + instance.Callsign()));

                    _container = ProcessContainers::ContainerAdministrator::Instance().Container(config.ContainerType, instance.Callsign(),
                                        searchPathsIt, volatilePath, instance.Configuration());
                }
            }

            ~ContainerProcess() override
            {
                if (_container.IsValid() == true) {
                    _container.Release();
                }
            }

        public:
            uint32_t Launch() override
            {
                uint32_t result = Core::ERROR_GENERAL;

                if (_container.IsValid() == true) {

                    // Note: replace below code with something more efficient when Iterators redesigned
                    Core::Process::Options::Iterator it(_process.Options());

                    std::vector<string> params;
                    while (it.Next() == true) {
                        params.emplace_back(it.Current());
                    }

                    Core::IteratorType<std::vector<string>, const string> temp(params);
                    if (_container->Start(_process.Command(), temp) == true) {
                        result = Core::ERROR_NONE;
                    }
                }

                return result;
            }
            Core::instance_id ParentPID() const override {
                return (static_cast<Core::instance_id>(_container->Pid()));
            }
            uint32_t EndProcess() override {
                uint32_t nextinterval = 0;
                Core::Process process(static_cast<uint32_t>(_container->Pid()));

                if (((process.Id() != 0) && (process.IsActive() == true)) || ((process.Id() == 0) && (_container->IsRunning() == true))) {
                    switch (Cycle()) {
                    case 0: if (process.Id() != 0) {
                                process.Kill(false);
                            }
                            else {
                                _container->Stop(0);
                            }
                            nextinterval = Communicator::SoftKillCheckWaitTime();
                            break;
                    case 1: if (process.Id() != 0) {
                                process.Kill(true);
                                nextinterval = Communicator::HardKillCheckWaitTime();
                            }
                            else {
                                ASSERT(false);
                                nextinterval = 0;
                            }
                            break;
                    case 2: _container->Stop(0);
                            nextinterval = 5;
                            break;
                    default:
                        // This should not happen. This is a very stubbern process. Can not be killed.
                        ASSERT(false);
                        break;
                    }
                }
                return nextinterval;
            }
            uint32_t RemoteId() const override
            {
                return _container->Pid();
            }

            void PostMortem() override;
            void Terminate() override;

            BEGIN_INTERFACE_MAP(ContainerProcess)
                INTERFACE_ENTRY(IRemoteConnection)
                INTERFACE_ENTRY(IMonitorableProcess)
            END_INTERFACE_MAP

        private:
            Core::ProxyType<ProcessContainers::IContainer> _container;
            Process _process;
        };

#endif

        class RemoteConnectionMap {
        private:
            class Info {
            public:
                Info() = delete;
                Info(Info&&) = delete;
                Info(const Info&) = delete;
                Info& operator=(Info&&) = delete;
                Info& operator=(const Info&) = delete;

                Info(Core::Event& event, const uint32_t interfaceId)
                    : _event(event)
                    , _interfaceId(interfaceId)
                    , _interface(nullptr)
                    , _launchCompleted(false) {
                }
                ~Info() = default;

            public:
                inline void Implementation(const Core::ProxyType<Core::IPCChannel>& channel, const Core::instance_id& implementation) {

                    ASSERT(_interface == nullptr);

                    // Get the interface pointer that was stored during the triggering of the event...
                    // It is reference counted so it has to be dereferenced by the caller.
                    RPC::Administrator::Instance().ProxyInstance(channel, implementation, true, _interfaceId, _interface);

                    _event.SetEvent();
                }
                inline void* Interface()
                {
                    return (_interface);
                }
                bool IsLaunchCompleted() const
                {
                    return (_launchCompleted);
                }
                void CompleteLaunch()
                {
                    _launchCompleted = true;
                }

            private:
                Core::Event& _event;
                uint32_t _interfaceId;
                void* _interface;
                bool _launchCompleted;
            };

            using RemoteConnections = std::unordered_map<uint32_t, RemoteConnection*>;
            using Observers = std::vector< RPC::IRemoteConnection::INotification*>;
            using Announcements = std::unordered_map<uint32_t, Info>;

        public:
            RemoteConnectionMap(RemoteConnectionMap&&) = delete;
            RemoteConnectionMap(const RemoteConnectionMap&) = delete;
            RemoteConnectionMap& operator=(const RemoteConnectionMap&) = delete;

            RemoteConnectionMap(Communicator& parent)
                : _adminLock()
                , _announcements()
                , _connections()
                , _parent(parent)
            {
            }
            virtual ~RemoteConnectionMap()
            {
                // All observers should have unregistered before this map get's destroyed !!!
                ASSERT(_observers.size() == 0);

                while (_observers.size() != 0) {
                    _observers.back()->Release();
                    _observers.pop_back();
                }

                // All connections must be terminated if we end up here :-)
                ASSERT(_connections.size() == 0);

                Destroy();
            }

        public:
            const string& Origin() const {
                return (_parent.Origin());
            }
            inline void Register(RPC::IRemoteConnection::INotification* sink)
            {
                ASSERT(sink != nullptr);

                if (sink != nullptr) {

                    _adminLock.Lock();

                    Observers::iterator entry(std::find(_observers.begin(), _observers.end(), sink));
                    ASSERT(entry == _observers.end());

                    if (entry == _observers.end()) {
                        sink->AddRef();
                        _observers.push_back(sink);

                        RemoteConnections::iterator index(_connections.begin());

                        // Report all Active Processes..
                        while (index != _connections.end()) {
                            if (index->second->IsOperational() == true) {
                                sink->Activated(&(*(index->second)));
                            }
                            index++;
                        }

                    }
                    _adminLock.Unlock();
                }
            }
            inline void Unregister(const RPC::IRemoteConnection::INotification* sink)
            {
                ASSERT(sink != nullptr);

                if (sink != nullptr) {

                    _adminLock.Lock();

                    Observers::iterator index(std::find(_observers.begin(), _observers.end(), sink));

                    ASSERT(index != _observers.end());

                    if (index != _observers.end()) {
                        (*index)->Release();
                        _observers.erase(index);
                    }

                    _adminLock.Unlock();
                }
            }
            inline void* Create(uint32_t& connectionId, const Object& instance, const Config& config, const uint32_t waitTime)
            {
                void* interfaceReturned = nullptr;

                connectionId = 0;

                _adminLock.Lock();

                RemoteConnection* result = _parent.CreateStarter(config, instance);

                ASSERT(result != nullptr);

                if (result != nullptr) {

                    Core::Event trigger(false, true);

                    // A reference for putting it in the list...
                    result->AddRef();

                    // We expect an announce interface message now...
                    const uint32_t id = result->Id();
                    _connections.insert(std::pair<uint32_t, RemoteConnection*>(id, result));
                    _announcements.emplace(std::piecewise_construct,
                        std::forward_as_tuple(id),
                        std::forward_as_tuple(trigger, instance.Interface()));

                    // Distributed launches can wait for IPC handled by the ResourceMonitor.
                    _adminLock.Unlock();

                    uint32_t launchResult = result->Launch();

                    _adminLock.Lock();

                    const auto launchAnnouncement = _announcements.find(id);

                    ASSERT(launchAnnouncement != _announcements.end());

                    launchAnnouncement->second.CompleteLaunch();

                    if (result->_channel.IsValid() == true) {
                        // An early announce linked this channel before the host-side PID was published.
                        result->_channel->Extension().RemoteProcessId(result->RemoteId());
                    }
                    _adminLock.Unlock();

                    // wait for the announce message to be exchanged
                    if ((launchResult == Core::ERROR_NONE) && (trigger.Lock(waitTime) == Core::ERROR_NONE)) {

                        _adminLock.Lock();

                        const auto completedAnnouncement = _announcements.find(id);

                        ASSERT(completedAnnouncement != _announcements.end());

                        interfaceReturned = completedAnnouncement->second.Interface();

                        _adminLock.Unlock();

                        if (interfaceReturned != nullptr) {
                            connectionId = id;
                        }

                    } else {
                        if (launchResult != Core::ERROR_NONE) {
                            SYSLOG(Logging::Error, (_T("Failed to launch remote object [%s]:[%s], host type [%u], error [%u]"), instance.ClassName().c_str(), instance.Callsign().c_str(), static_cast<uint32_t>(instance.Type()), launchResult));
                        } else {
                            SYSLOG(Logging::Error, (_T("Timed out waiting %u ms for remote object [%s]:[%s] to announce, host type [%u]"), waitTime, instance.ClassName().c_str(), instance.Callsign().c_str(), static_cast<uint32_t>(instance.Type())));
                        }

                        // Seems we could not start the application. Cleanout
                        result->Terminate();
                    }

                    _adminLock.Lock();

                    // Kill the Event registration. We are no longer interested in what will be hapening..
                    _announcements.erase(id);

                    result->Release();
                }
                _adminLock.Unlock();

                return (interfaceReturned);
            }
            inline void Closed(const uint32_t id)
            {
                // First do an activity check on all processes registered.
                _adminLock.Lock();

                RemoteConnections::iterator index(_connections.find(id));

                if (index == _connections.end()) {

                    _adminLock.Unlock();

                } else {
                    Communicator::RemoteConnection* connection = index->second;
                    connection->AddRef();

                    // Remove any channel associated, we had.
                    Core::ProxyType<Core::IPCChannel> destructed = index->second->Channel();
                    index->second->Close();

                    Observers::iterator observer(_observers.begin());

                    _parent.Closed(destructed);

                    while (observer != _observers.end()) {
                        (*observer)->Deactivated(index->second);
                        observer++;
                    }


                    // Release this entry, do not wait till it get's overwritten.
                    index->second->Release();
                    _connections.erase(index);
                    _adminLock.Unlock();

                    // Don't forget to close on our side as well, if it is not already closed....
                    connection->Terminate();
                    connection->Release();
                }
            }
            inline Communicator::RemoteConnection* Connection(const uint32_t id)
            {
                Communicator::RemoteConnection* result = nullptr;

                _adminLock.Lock();

                RemoteConnections::iterator index(_connections.find(id));

                if (index != _connections.end()) {
                    result = index->second;
                    result->AddRef();
                }

                _adminLock.Unlock();

                return (result);
            }
            inline void Destroy()
            {
                // First do an activity check on all processes registered.
                _adminLock.Lock();

                while (_connections.size() > 0) {
                    TRACE_L1("Forcefully closing open RPC Server connection: %d", _connections.begin()->second->Id());

                    _connections.begin()->second->Terminate();
                    _connections.begin()->second->Release();
                    _connections.erase(_connections.begin());
                }

                _adminLock.Unlock();
            }
            void* Announce(Core::ProxyType<Client>& channel, const Data::Init& info, Data::Setup& response)
            {
                void* result = nullptr;

                _adminLock.Lock();

                response.Action(Data::Output::NONE);

                if (info.IsRequested() == true) {

                    Request(channel, info);
                } else {

                    if (channel->Extension().IsRegistered() == false) {

                        // This is an announce message from a process that wasn't created by us. So typically this is
                        // An RPC client reaching out to an RPC server. The RPCServer does not spawn processes it just
                        // listens for clients requesting service.
                        Communicator::RemoteConnection* remoteConnection = Core::ServiceType<RemoteConnection>::Create<RemoteConnection>(channel, info.ProcessId());
                        ASSERT(remoteConnection != nullptr);

                        channel->Extension().Link(*this, remoteConnection->Id(), remoteConnection->RemoteId());

                        // Add ref is done during the creation, no need to take another reference unless we also would release it after
                        // insertion :-)
                        _connections.emplace(
                            std::piecewise_construct,
                                std::forward_as_tuple(remoteConnection->Id()),
                                std::forward_as_tuple(remoteConnection));

                        Activated(remoteConnection);
                    }

                    result = Handle(channel, info, response);
                }

                _adminLock.Unlock();

                return (result);
            }
            void Terminated(RPC::IRemoteConnection* connection)
            {
                _adminLock.Lock();
                Observers::iterator index(_observers.begin());
                while (index != _observers.end()) {
                    (*index)->Terminated(connection);
                    index++;
                }
                _adminLock.Unlock();
            }

        private:
            void Activated(RPC::IRemoteConnection* connection)
            {
                Observers::iterator index(_observers.begin());
                while (index != _observers.end()) {
                    (*index)->Activated(connection);
                    index++;
                }
            }
            void Request(Core::ProxyType<Client>& channel, const Data::Init& info)
            {
               RemoteConnections::iterator index(_connections.find(info.ConnectionId()));

                ASSERT(index != _connections.end());
                ASSERT(index->second->IsOperational() == false);

                // This is when we requested this interface/object to be created, there must be already an
                // administration, it is just not complete.... yet!!!!
                index->second->Open(channel, info.ProcessId());
                const auto pendingLaunch = _announcements.find(index->second->Id());
                // Use RemoteId() rather than the reported process id, as for spawned processes we know the pid
                // ourselves. Do not read it during Launch(); Create() refreshes the PID once launch completes.
                const uint32_t remoteProcessId = ((pendingLaunch == _announcements.end()) || (pendingLaunch->second.IsLaunchCompleted() == true))
                    ? index->second->RemoteId() : 0;
                channel->Extension().Link(*this, index->second->Id(), remoteProcessId);

                Activated(index->second);

                auto processConnection = _announcements.find(index->second->Id());

                if (processConnection != _announcements.end()) {

                    Core::ProxyType<Core::IPCChannel> baseChannel(channel);

                    ASSERT(info.Implementation());

                    processConnection->second.Implementation(baseChannel, info.Implementation());
                } else {
                    // No one picks it up, release it..
                    // TODO: Release an object that will never be used...
                }
            }

            void* Handle(Core::ProxyType<Client>& channel, const Data::Init& info, Data::Setup& response)
            {
                Core::ProxyType<Core::IPCChannel> baseChannel(channel);
                ASSERT(baseChannel.IsValid() == true);

                void* result = nullptr;

                if (info.IsOffer() == true) {

                    Core::instance_id implementation = info.Implementation();
                    ASSERT(implementation != 0);

                    void* realIF = nullptr;

                    ProxyStub::UnknownProxy* base = Administrator::Instance().ProxyInstance(baseChannel, implementation, false, info.InterfaceId(), realIF);
                    ASSERT(base != nullptr);

                    if (base != nullptr) {
                        Core::IUnknown* realIFbase = base->Parent();
                        ASSERT(realIFbase != nullptr);

                        _parent.Offer(realIFbase, info.InterfaceId());

                        base->Complete(response);
                    }

                } else if (info.IsRevoke() == true) {

                    Core::instance_id implementation = info.Implementation();
                    ASSERT(implementation != 0);

                    void* realIF = nullptr;

                    ProxyStub::UnknownProxy* base = Administrator::Instance().ProxyFind(baseChannel, implementation, info.InterfaceId(), realIF);

                    if (base != nullptr) {
                        Core::IUnknown* realIFbase = base->Parent();
                        ASSERT(realIFbase != nullptr);

                        base->AddRef();
                        _parent.Revoke(realIFbase, info.InterfaceId());

                        base->Complete(response);
                    }

                } else if (info.InterfaceId() != static_cast<uint32_t>(~0)) {

                    // See if we have something we can return right away, if it has been requested..
                    result = _parent.Acquire(info.ClassName(), info.InterfaceId(), info.VersionId());

                    if (result != nullptr) {
                        Administrator::Instance().RegisterInterface(baseChannel, result, info.InterfaceId());
                    }
                }

                return (result);
            }

        private:
            mutable Core::CriticalSection _adminLock;
            Announcements _announcements;
            RemoteConnections _connections;
            Observers _observers;
            Communicator& _parent;
        };
        class ChannelServer : public Core::IPCChannelServerType<ChannelLink, true> {
        private:
            using BaseClass = Core::IPCChannelServerType<ChannelLink, true>;

            class AnnounceHandler : public Core::IIPCServer {
            public:
                AnnounceHandler() = delete;
                AnnounceHandler(AnnounceHandler&&) = delete;
                AnnounceHandler(const AnnounceHandler&) = delete;
                AnnounceHandler& operator=(AnnounceHandler&&) = delete;
                AnnounceHandler& operator=(const AnnounceHandler&) = delete;

                AnnounceHandler(ChannelServer& parent)
                    : _parent(parent) {
                }
                ~AnnounceHandler() override = default;

            public:
                void Procedure(Core::IPCChannel& channel, Core::ProxyType<Core::IIPC>& data) override {

                    // Use static_cast + label check instead of dynamic_cast
                    // to avoid cross-dylib RTTI failure on macOS (see
                    // Administrator.h ExtractInvokeMessage for details).
                    ASSERT(data.IsValid() && data->Label() == AnnounceMessage::Id());
                    AnnounceMessage* rawMsg =
                        static_cast<AnnounceMessage*>(const_cast<Core::IIPC*>(data.operator->()));
                    Core::ProxyType<AnnounceMessage> message(
                        static_cast<Core::IReferenceCounted&>(*rawMsg), *rawMsg);

                    ASSERT(message.IsValid() == true);
                    ASSERT(dynamic_cast<Client*>(&channel) != nullptr);

                    // Validate if the frame coming in is properly formatted..
                    if (message->Parameters().IsValid() == false) {
                        SYSLOG(Logging::Error, (_T("COMRPC Announce message incorrectly formatted!")));
                    }
                    else {
                        Core::ProxyType<Client> proxyChannel(static_cast<Client&>(channel));

                        string jsonDefaultMessagingSettings;
                        string jsonDefaultWarningReportingSettings;

                        #if defined(WARNING_REPORTING_ENABLED)
                        jsonDefaultWarningReportingSettings = WarningReporting::WarningReportingUnit::Instance().Defaults();
                        #endif

                        void* result = _parent.Announce(proxyChannel, message->Parameters(), message->Response());

                        message->Response().Set(instance_cast<void*>(result), proxyChannel->Extension().ConnectionId(), _parent.ProxyStubPath(), jsonDefaultMessagingSettings, jsonDefaultWarningReportingSettings);

                        // We are done, report completion
                        channel.ReportResponse(data);
                    }
                }

            private:
                ChannelServer& _parent;
            };

        public:
            ChannelServer(ChannelServer&&) = delete;
            ChannelServer(const ChannelServer&) = delete;
            ChannelServer& operator=(ChannelServer&&) = delete;
            ChannelServer& operator=(const ChannelServer&) = delete;

            PUSH_WARNING(DISABLE_WARNING_THIS_IN_MEMBER_INITIALIZER_LIST)
            ChannelServer(
                const Core::NodeId& remoteNode,
                RemoteConnectionMap& processes,
                const string& proxyStubPath)
                : BaseClass(remoteNode, CommunicationBufferSize)
                , _proxyStubPath(proxyStubPath)
                , _connections(processes) {
                BaseClass::Register(InvokeMessage::Id(), Core::ProxyType<Core::IIPCServer>(Core::ProxyType<InvokeHandler>::Create()));
                BaseClass::Register(AnnounceMessage::Id(), Core::ProxyType<Core::IIPCServer>(Core::ProxyType<AnnounceHandler>::Create(*this)));
            }
            ChannelServer(
                const Core::NodeId& remoteNode,
                RemoteConnectionMap& processes,
                const string& proxyStubPath,
                const Core::ProxyType<Core::IIPCServer>& handler)
                : BaseClass(remoteNode, CommunicationBufferSize)
                , _proxyStubPath(proxyStubPath)
                , _connections(processes) {
                BaseClass::Register(InvokeMessage::Id(), handler);
                BaseClass::Register(AnnounceMessage::Id(), Core::ProxyType<Core::IIPCServer>(Core::ProxyType<AnnounceHandler>::Create(*this)));
            }
POP_WARNING()

            ~ChannelServer() {
                BaseClass::Unregister(AnnounceMessage::Id());
                BaseClass::Unregister(InvokeMessage::Id());
            }

        public:
            inline const string& ProxyStubPath() const {
                return (_proxyStubPath);
            }

        private:
            inline void* Announce(Core::ProxyType<Client>& channel, const Data::Init& info, Data::Setup& response)
            {
                // We are in business, register the process with this channel.
                return (_connections.Announce(channel, info, response));
            }

        private:
            const string _proxyStubPath;
            RemoteConnectionMap& _connections;
        };

    protected:
        virtual RemoteConnection* CreateStarter(const Config& config, const Object& instance)
        {
            RemoteConnection* result = nullptr;

            if (instance.Type() == Object::HostType::LOCAL) {
                result = Core::ServiceType<LocalProcess>::Create<RemoteConnection>(config, instance, _connectionMap);
            }
            else if (instance.Type() == Object::HostType::CONTAINER) {
#ifdef PROCESSCONTAINERS_ENABLED
                result = Core::ServiceType<ContainerProcess>::Create<RemoteConnection>(config, instance, _connectionMap);
#else
                SYSLOG(Logging::Error, (_T("Cannot create Container process for %s, this version was not build with Container support"), instance.ClassName().c_str()));
#endif
            }

            return result;
        }
        void LoadProxyStubs(const string& pathName);

    public:
        using Danglings = Administrator::Danglings;

        Communicator() = delete;
        Communicator(Communicator&&) = delete;
        Communicator(const Communicator&) = delete;
        Communicator& operator=(Communicator&&) = delete;
        Communicator& operator=(const Communicator&) = delete;

        Communicator(
            const Core::NodeId& node,
            const string& proxyStubPath,
            const TCHAR* sourceName = nullptr);
        Communicator(
            const Core::NodeId& node,
            const string& proxyStubPath,
            const Core::ProxyType<Core::IIPCServer>& handler,
            const TCHAR* sourceName = nullptr);
            virtual ~Communicator();


    public:
        // void action(const Client& client)
        template<typename ACTION>
        void Visit(ACTION&& action) {
            _ipcServer.Visit(action);
        }
        // void action(const Client& client)
        template<typename ACTION>
        void Visit(ACTION&& action) const {
            _ipcServer.Visit(action);
        }
        const string& Origin() const {
            return (_source);
        }
        inline bool IsListening() const
        {
            return (_ipcServer.IsListening());
        }
        inline uint32_t Open(const uint32_t waitTime)
        {
            return (_ipcServer.Open(waitTime));
        }
        inline uint32_t Close(const uint32_t waitTime)
        {
            return (_ipcServer.Close(waitTime));
        }
        inline const string& Connector() const
        {
            return (_ipcServer.Connector());
        }
        inline const string& ProxyStubPath() const
        {
            return (_ipcServer.ProxyStubPath());
        }
        void ForcedDestructionTimes(const uint8_t softKillCheckWaitTime, const uint8_t hardKillCheckWaitTime)
        {
            _softKillCheckWaitTime = softKillCheckWaitTime;
            _hardKillCheckWaitTime = hardKillCheckWaitTime;
        }
        static uint8_t SoftKillCheckWaitTime()
        {
            return _softKillCheckWaitTime;
        }
        static uint8_t HardKillCheckWaitTime()
        {
            return _hardKillCheckWaitTime;
        }
        inline void Register(RPC::IRemoteConnection::INotification* sink)
        {
            _connectionMap.Register(sink);
        }
        inline void Unregister(const RPC::IRemoteConnection::INotification* sink)
        {
            _connectionMap.Unregister(sink);
        }
        inline IRemoteConnection* Connection(const uint32_t id)
        {
            return (_connectionMap.Connection(id));
        }
        inline void* Create(uint32_t& connectionId, const Object& instance, const Config& config, const uint32_t waitTime)
        {
            return (_connectionMap.Create(connectionId, instance, config, waitTime));
        }
        void Destroy()
        {
            _connectionMap.Destroy();
        }
        void Destroy(const uint32_t id);

    private:
        void Closed(const Core::ProxyType<Core::IPCChannel>& channel)
        {
            Danglings deadProxies;

            RPC::Administrator::Instance().DeleteChannel(channel, deadProxies);

            if(!deadProxies.empty())
            {
                Dangling(std::move(deadProxies));
            }
        }
        virtual void* Acquire(const string& /* className */, const uint32_t /* interfaceId */, const uint32_t /* version */)
        {
            return (nullptr);
        }
        virtual void Offer(Core::IUnknown* /* remote */, const uint32_t /* interfaceId */) {
        }
        virtual void Revoke(const Core::IUnknown* /* remote */, const uint32_t /* interfaceId */) {
        }
        virtual void Dangling(Danglings&& proxies){
            TRACE_L1("Implement this to gracefully handle the dangling proxies acquired through this channel!!!");
            Danglings::const_iterator loop(proxies.begin());
            while (loop != proxies.end()) {
                // To avoid race conditions, the creation of the deadProxies took a reference
                // on the interfaces, we presented here. Do not forget to release this reference.
                (*loop).second->Release();
                loop++;
            }
        }

    private:
        const string _source;
        RemoteConnectionMap _connectionMap;
        ChannelServer _ipcServer;
        static uint8_t _softKillCheckWaitTime;
        static uint8_t _hardKillCheckWaitTime;
    };

    class EXTERNAL ClientMetadata {
    public:
        ClientMetadata() = delete;
        ClientMetadata(ClientMetadata&&) = delete;
        ClientMetadata(const ClientMetadata&) = delete;
        ClientMetadata& operator=(ClientMetadata&&) = delete;
        ClientMetadata& operator=(const ClientMetadata&) = delete;

        ClientMetadata(Core::IPCChannelType<Core::SocketPort, ClientMetadata>* channel)
            : _socketPort(channel->Source())
        {
        }
        ~ClientMetadata() = default;

    public:
        uint32_t Id() const
        {
            return (_socketPort.Descriptor());
        }
        string Origin() const {
            return (_socketPort.RemoteId());
        }

    private:
        // Non ref-counted reference to our parent, of which we are a composit :-)
        Core::SocketPort& _socketPort;
    };


    class EXTERNAL CommunicatorClient : public Core::IPCChannelClientType<ClientMetadata, false, true>, public Core::IDispatchType<Core::IIPC> {
    private:
        using BaseClass = Core::IPCChannelClientType<ClientMetadata, false, true>;

        class AnnounceHandler : public Core::IIPCServer {
        public:
            AnnounceHandler() = delete;
            AnnounceHandler(AnnounceHandler&&) = delete;
            AnnounceHandler(const AnnounceHandler&) = delete;
            AnnounceHandler& operator=(AnnounceHandler&&) = delete;
            AnnounceHandler& operator=(const AnnounceHandler&) = delete;

            AnnounceHandler(CommunicatorClient& parent)
                : _parent(parent) {
            }
            ~AnnounceHandler() override = default;

        public:
            void Procedure(IPCChannel& channel, Core::ProxyType<Core::IIPC>& data) override
            {
                // Oke, see if we can reference count the IPCChannel
                Core::ProxyType<Core::IPCChannel> refChannel(channel);

                // Use static_cast + label check instead of dynamic_cast
                // (see Administrator.h ExtractInvokeMessage for rationale).
                ASSERT(data.IsValid() && data->Label() == RPC::AnnounceMessage::Id());
                RPC::AnnounceMessage* rawMsg =
                    static_cast<RPC::AnnounceMessage*>(const_cast<Core::IIPC*>(data.operator->()));
                Core::ProxyType<RPC::AnnounceMessage> message(
                    static_cast<Core::IReferenceCounted&>(*rawMsg), *rawMsg);

                ASSERT(refChannel.IsValid());

                const string className(message->Parameters().ClassName());
                const uint32_t interfaceId(message->Parameters().InterfaceId());
                const uint32_t versionId(message->Parameters().VersionId());

                Core::instance_id implementation = instance_cast<void*>(_parent.Acquire(className, interfaceId, versionId));
                message->Response().Implementation(implementation);

                channel.ReportResponse(data);
            }

        private:
            CommunicatorClient& _parent;
        };

    public:
        CommunicatorClient() = delete;
        CommunicatorClient(CommunicatorClient&&) = delete;
        CommunicatorClient(const CommunicatorClient&) = delete;
        CommunicatorClient& operator=(CommunicatorClient&&) = delete;
        CommunicatorClient& operator=(const CommunicatorClient&) = delete;

        CommunicatorClient(
            const Core::NodeId& remoteNode);
        CommunicatorClient(
            const Core::NodeId& remoteNode,
            const Core::ProxyType<Core::IIPCServer>& handler);
        ~CommunicatorClient();

    public:
        inline uint32_t ConnectionId() const {
            return _connectionId;
        }

        // Open a communication channel with this process, no need for an initial exchange
        uint32_t Open(const uint32_t waitTime);

        template <typename INTERFACE>
        inline INTERFACE* Open(const string& className, const uint32_t version = static_cast<uint32_t>(~0), const uint32_t waitTime = CommunicationTimeOut)
        {
            INTERFACE* result = nullptr;

            if (Open(waitTime, className, INTERFACE::ID, version) == Core::ERROR_NONE) {
                // Oke we could open the channel, lets get the interface
                result = WaitForCompletion<INTERFACE>(waitTime);
            }

            return (result);
        }

        // Open and offer the requested interface (Applicable if the ThunderPlugin starts the RPCClient)
        uint32_t Open(const uint32_t waitTime, const uint32_t interfaceId, void* implementation, const uint32_t connectionId);

        template <typename INTERFACE>
        INTERFACE* Acquire(const uint32_t waitTime, const string& className, const uint32_t versionId)
        {
            INTERFACE* result(nullptr);

            if (BaseClass::IsOpen() == true) {

                _announceMessage.Parameters().Set(Core::ProcessInfo().Id(), className, INTERFACE::ID, versionId);

                // Lock event until Dispatch() sets it.
                if (BaseClass::Invoke(Core::ProxyType<RPC::AnnounceMessage>(_announceMessage), waitTime) == Core::ERROR_NONE) {

                    ASSERT(_announceMessage.Parameters().InterfaceId() == INTERFACE::ID);
                    ASSERT(_announceMessage.Parameters().Implementation() == 0);

                    Core::instance_id implementation(_announceMessage.Response().Implementation());

                    if (implementation) {
                        Core::ProxyType<Core::IPCChannel> baseChannel(*this);

                        ASSERT(baseChannel.IsValid() == true);

                        Administrator::Instance().ProxyInstance(baseChannel, implementation, true, result);
                    }
                }
            }

            return (result);
        }
        template <typename INTERFACE>
        inline uint32_t Offer(INTERFACE* offer, const uint32_t version VARIABLE_IS_NOT_USED = static_cast<uint32_t>(~0), const uint32_t waitTime = CommunicationTimeOut)
        {
            uint32_t result(Core::ERROR_NONE);

            if (BaseClass::IsOpen() == true) {

                _announceMessage.Parameters().Set(Core::ProcessInfo().Id(), INTERFACE::ID, instance_cast<void*>(offer), Data::Init::OFFER);

                Core::ProxyType<Core::IPCChannel> baseChannel(*this);
                ASSERT(baseChannel.IsValid() == true);

                // Ensure the offer instance is known to security if it is used before the call with cached AddRef returns.
                const RPC::InstanceRecord localInstances[] = { { RPC::instance_cast(offer), static_cast<uint32_t>(INTERFACE::ID) }, { 0, 0 } };
                baseChannel->CustomData(localInstances);

                BaseClass::Invoke(Core::ProxyType<RPC::AnnounceMessage>(_announceMessage), waitTime);

                // Lock event until Dispatch() sets it.
                if (_announceEvent.Lock(waitTime) == Core::ERROR_NONE) {

                    ASSERT(_announceMessage.Parameters().InterfaceId() == INTERFACE::ID);
                    ASSERT(_announceMessage.Parameters().Implementation() != 0);

                    const Data::Output::mode action = _announceMessage.Response().Action();
                    ASSERT(action != Data::Output::mode::CACHED_RELEASE);

                    if (action == Data::Output::mode::CACHED_ADDREF) {
                        Administrator::Instance().AddRef(baseChannel, offer, INTERFACE::ID);
                    }
                } else {
                    result = Core::ERROR_BAD_REQUEST;
                }

                baseChannel->CustomData(nullptr);
            }

            return (result);
        }
        template <typename INTERFACE>
        inline uint32_t Revoke(INTERFACE* offer, const uint32_t version VARIABLE_IS_NOT_USED = static_cast<uint32_t>(~0), const uint32_t waitTime = CommunicationTimeOut)
        {
            uint32_t result(Core::ERROR_NONE);

            if (BaseClass::IsOpen() == true) {

                _announceMessage.Parameters().Set(Core::ProcessInfo().Id(), INTERFACE::ID, instance_cast<void*>(offer), Data::Init::REVOKE);

                Core::ProxyType<Core::IPCChannel> baseChannel(*this);
                ASSERT(baseChannel.IsValid() == true);

                const RPC::InstanceRecord localInstances[] = { { RPC::instance_cast(offer), static_cast<uint32_t>(INTERFACE::ID) }, { 0, 0 } };
                baseChannel->CustomData(localInstances);

                BaseClass::Invoke(Core::ProxyType<RPC::AnnounceMessage>(_announceMessage), waitTime);

                // Lock event until Dispatch() sets it.
                if (_announceEvent.Lock(waitTime) == Core::ERROR_NONE) {

                    ASSERT(_announceMessage.Parameters().InterfaceId() == INTERFACE::ID);
                    ASSERT(_announceMessage.Parameters().Implementation() != 0);

                    const Data::Output::mode action = _announceMessage.Response().Action();

                    if (action == Data::Output::mode::CACHED_RELEASE) {
                        Administrator::Instance().Release(baseChannel, offer, INTERFACE::ID, 1);
                    }
                    else if (action == Data::Output::mode::CACHED_ADDREF) {
                        Administrator::Instance().AddRef(baseChannel, offer, INTERFACE::ID);
                    }
                } else {
                    result = Core::ERROR_BAD_REQUEST;
                }

                baseChannel->CustomData(nullptr);
            }

            return (result);
        }

        uint32_t Close(const uint32_t waitTime);

        virtual void* Acquire(const string&, const uint32_t, const uint32_t)
        {
            // This would be a Server, asking a client for a service (interface)... Interesting. I guess the 
	    // derived version of this interface should implement this :-)
	    ASSERT(false);
	    return (nullptr);
        }

    private:
        // Open and request an interface from the other side on the announce message (Any RPC client uses this)
        uint32_t Open(const uint32_t waitTime, const string& className, const uint32_t interfaceId, const uint32_t version);

        // If the Open, with a request was made, this method waits for the requested interface.
        template <typename INTERFACE>
        inline INTERFACE* WaitForCompletion(const uint32_t waitTime)
        {
            INTERFACE* result = nullptr;

            ASSERT(_announceMessage.Parameters().InterfaceId() == INTERFACE::ID);
            ASSERT(_announceMessage.Parameters().Implementation() == 0);

            // Lock event until Dispatch() sets it.
            if (_announceEvent.Lock(waitTime) == Core::ERROR_NONE) {

                Core::instance_id implementation(_announceMessage.Response().Implementation());

                if (implementation) {
                    Core::ProxyType<Core::IPCChannel> baseChannel(*this);

                    ASSERT(baseChannel.IsValid() == true);

                    Administrator::Instance().ProxyInstance(baseChannel, implementation, true, result);
                }
            }

            return (result);
        }
        inline bool WaitForCompletion(const uint32_t waitTime)
        {
            // Lock event until Dispatch() sets it.
            return (_announceEvent.Lock(waitTime) == Core::ERROR_NONE);
        }
        void Dispatch(Core::IIPC& element) override;

    protected:
        void StateChange() override;

    private:
        Core::ProxyObject<RPC::AnnounceMessage> _announceMessage;
        Core::Event _announceEvent;
        uint32_t _connectionId;
    };

    using EnvironmentIterator = IteratorType<IEnvironmentIterator>;

}
}

#endif // __COM_PROCESSLAUNCH_H

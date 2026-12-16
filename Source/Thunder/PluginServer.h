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

#ifndef __WEBBRIDGEPLUGINSERVER_H
#define __WEBBRIDGEPLUGINSERVER_H
#include "Module.h"
#include "SystemInfo.h"
#include "Config.h"
#include "IRemoteInstantiation.h"
#include "WarningReportingCategories.h"
#include "PostMortem.h"
#include <atomic>

#ifndef HOSTING_COMPROCESS
#error "Please define the name of the COM process!!!"
#endif

#define MAX_EXTERNAL_WAITS 2000 /* Wait for 2 Seconds */

#ifdef HIBERNATE_SUPPORT_ENABLED
#ifndef HIBERNATE_WAKEUP_TIMEOUT
#define HIBERNATE_WAKEUP_TIMEOUT 10000 /* ms */
#endif
#endif // HIBERNATE_SUPPORT_ENABLED

namespace Thunder {

namespace Core {
    template<typename CONTENT, typename FORWARDER> 
    class ThrottleQueueType {
    private:
        using Queue = std::queue<CONTENT>;

    public:
        ThrottleQueueType(ThrottleQueueType<CONTENT, FORWARDER>&&) = delete;
        ThrottleQueueType(const ThrottleQueueType<CONTENT, FORWARDER>&) = delete;
        ThrottleQueueType<CONTENT, FORWARDER>& operator= (ThrottleQueueType<CONTENT, FORWARDER>&&) = delete;
        ThrottleQueueType<CONTENT, FORWARDER>& operator= (const ThrottleQueueType<CONTENT, FORWARDER>&) = delete;

        template <typename... Args>
        ThrottleQueueType(Args&&... args)
            : _adminLock()
            , _forwarder(std::forward<Args>(args)...)
            , _slots(1)
            , _used(0)
            , _queue()
#ifdef __CORE_WARNING_REPORTING__
            , _lastPop(0)
#endif
        {
        }
        ~ThrottleQueueType() = default;

    public:
        inline void Slots(const uint32_t slots) {
            _slots = slots;
        }
        inline uint32_t Slots() const {
            return (_slots);
        }
        inline uint32_t Used() const {
            return (_used);
        }
        inline void Push(CONTENT&& object) {
            _adminLock.Lock();
            if ((_used < _slots) || (_slots == 0)) {
                _used++;
                _forwarder.Submit(std::move(object));
            }
            else {
                _queue.emplace(object);

                REPORT_OUTOFBOUNDS_WARNING(WarningReporting::FlowControlQueueSize, _queue.size());
            }
            _adminLock.Unlock();
        }
        inline void Pop() {
            _adminLock.Lock();
            ASSERT(_used > 0);
            if (_queue.empty() == false) {
                _forwarder.Submit(std::forward<CONTENT>(_queue.front()));
                _queue.pop();

                REPORT_OUTOFBOUNDS_WARNING(WarningReporting::FlowControlJobTime, ((_lastPop != 0) ? ((Core::Time::Now().Ticks() - _lastPop) / 1000) : 0 ));

#ifdef __CORE_WARNING_REPORTING__
                _lastPop = Core::Time::Now().Ticks();
#endif
            }
            else {
                _used--;
            }
            _adminLock.Unlock();
        }

    private:
        Core::CriticalSection _adminLock;
        FORWARDER _forwarder;
        uint32_t _slots;
        uint32_t _used;
        Queue _queue;
#ifdef __CORE_WARNING_REPORTING__
        Core::Time::microsecondsfromepoch _lastPop;
#endif
    };
}

namespace Plugin {
    class Controller;
}

namespace PluginHost {

    class Server {
    public:
        static const TCHAR* ConfigFile;
        static const TCHAR* PluginOverrideDirectory;
        static const TCHAR* ExtensionsConfigDirectory;
        static const TCHAR* PluginConfigDirectory;
        static const TCHAR* CommunicatorConnector;

        using Shells = std::unordered_map<string, PluginHost::IShell*>;

    private:
        class ServiceMap;
        friend class Plugin::Controller;

        class WorkerPoolImplementation : public Core::WorkerPool, public Core::ThreadPool::ICallback {
        private:
            class Dispatcher : public Core::ThreadPool::IDispatcher {
            public:
                Dispatcher(Dispatcher&&) = delete;
                Dispatcher(const Dispatcher&) = delete;
                Dispatcher& operator=(Dispatcher&&) = delete;
                Dispatcher& operator=(const Dispatcher&) = delete;

                Dispatcher() = default;
                ~Dispatcher() override = default;

            private:
                void Initialize() override {
                }
                void Deinitialize() override {
                }
                void Dispatch(Core::IDispatch* job) override;
            };

        public:
            using Core::WorkerPool::Snapshot;

            WorkerPoolImplementation() = delete;
            WorkerPoolImplementation(WorkerPoolImplementation&&) = delete;
            WorkerPoolImplementation(const WorkerPoolImplementation&) = delete;
            WorkerPoolImplementation& operator=(WorkerPoolImplementation&&) = delete;
            WorkerPoolImplementation& operator=(const WorkerPoolImplementation&) = delete;

            WorkerPoolImplementation(const uint8_t threadCount, const uint32_t stackSize, const uint32_t queueSize, const uint8_t lowPriorityThreadCount, const uint8_t mediumPriorityThreadCount)
                : Core::WorkerPool(threadCount, stackSize, queueSize, &_dispatch, this, lowPriorityThreadCount, mediumPriorityThreadCount)
                , _dispatch()
            {
                SYSLOG(Logging::Startup, (_T("<PID:%d>: WorkerPool config: created threads=%d, queue size=%u, stack size=%u, low priority limit=%d, medium priority limit=%d"),
                    Core::ProcessInfo().Id(),
                    threadCount,
                    queueSize,
                    stackSize,
                    lowPriorityThreadCount,
                    mediumPriorityThreadCount));
                Run();
            }
            ~WorkerPoolImplementation() override = default;

        public:
            void Idle() override
            {
                // Could be that we can now drop the dynamic library...
                Core::ServiceAdministrator::Instance().FlushLibraries();
            }
            void Snapshot(PluginHost::Metadata::Server& data) const
            {
                const Core::WorkerPool::Metadata& snapshot = Core::WorkerPool::Snapshot();

                for (const string& jobInfo : snapshot.Pending) {
                    data.PendingRequests.Add() = jobInfo;
                }

                for (uint8_t teller = 0; teller < snapshot.Slots; teller++) {
                    // Example of why copy-constructor and assignment constructor should be equal...
                    Core::JSON::DecUInt32 newElement;
                    data.ThreadPoolRuns.Add() = snapshot.Slot[teller];
                }
            }

        private:
            Dispatcher _dispatch;
        };

        class FactoriesImplementation : public IFactories {
        public:
            FactoriesImplementation(FactoriesImplementation&&) = delete;
            FactoriesImplementation(const FactoriesImplementation&) = delete;
            FactoriesImplementation& operator=(FactoriesImplementation&&) = delete;
            FactoriesImplementation& operator=(const FactoriesImplementation&) = delete;

            FactoriesImplementation()
                : _requestFactory(5)
                , _responseFactory(5)
                , _fileBodyFactory(5)
                , _jsonRPCFactory(5)
            {
            }
            ~FactoriesImplementation() override = default;

        public:
            void Statistics(uint32_t& requests, uint32_t& responses, uint32_t& fileBodies, uint32_t& jsonrpc) const {
                requests = _requestFactory.Count();
                responses = _responseFactory.Count();
                fileBodies = _fileBodyFactory.Count();
                jsonrpc = _jsonRPCFactory.Count();
            }
            Core::ProxyType<Web::Request> Request() override
            {
                return (_requestFactory.Element());
            }
            Core::ProxyType<Web::Response> Response() override
            {
                return (_responseFactory.Element());
            }
            Core::ProxyType<Web::FileBody> FileBody() override
            {
                return (_fileBodyFactory.Element());
            }
            Core::ProxyType<Web::JSONRPC::Body> JSONRPC() override
            {
                return (Core::ProxyType< Web::JSONRPC::Body> (_jsonRPCFactory.Element()));
            }

        private:
            Core::ProxyPoolType<Web::Request> _requestFactory;
            Core::ProxyPoolType<Web::Response> _responseFactory;
            Core::ProxyPoolType<Web::FileBody> _fileBodyFactory;
            Core::ProxyPoolType<PluginHost::JSONRPCMessage> _jsonRPCFactory;
        };

        // Trace class for internal information of the PluginHost
        class Activity {
        public:
            Activity(Activity&&) = delete;
            Activity(const Activity&) = delete;
            Activity& operator=(Activity&&) = delete;
            Activity& operator=(const Activity& a_RHS) = delete;

            Activity(const TCHAR formatter[], ...)
            {
                va_list ap;
                va_start(ap, formatter);
                Core::Format(_text, formatter, ap);
                va_end(ap);
            }
            Activity(const string& text)
                : _text(Core::ToString(text))
            {
            }
            ~Activity() = default;

        public:
            inline const char* Data() const
            {
                return (_text.c_str());
            }
            inline uint16_t Length() const
            {
                return (static_cast<uint16_t>(_text.length()));
            }

        private:
            std::string _text;
        };
        class WebFlow {
        public:
            WebFlow(WebFlow&&) = delete;
            WebFlow(const WebFlow&) = delete;
            WebFlow& operator=(WebFlow&&) = delete;
            WebFlow& operator=(const WebFlow&) = delete;

            WebFlow(const Core::ProxyType<Request>& request)
            {
                if (request.IsValid() == true) {
                    string text;

                    request->ToString(text);

                    _text = Core::ToString(string('\n' + text + '\n'));
                }
            }
            WebFlow(const Core::ProxyType<Web::Response>& response)
            {
                if (response.IsValid() == true) {
                    string text;

                    response->ToString(text);

                    _text = Core::ToString(string('\n' + text + '\n'));
                }
            }
            ~WebFlow() = default;

        public:
            inline const char* Data() const
            {
                return (_text.c_str());
            }
            inline uint16_t Length() const
            {
                return (static_cast<uint16_t>(_text.length()));
            }

        private:
            std::string _text;
        };
        class SocketFlow {
        public:
            SocketFlow(SocketFlow&&) = delete;
            SocketFlow(const SocketFlow&) = delete;
            SocketFlow& operator=(SocketFlow&&) = delete;
            SocketFlow& operator=(const SocketFlow&) = delete;

            SocketFlow(const Core::ProxyType<Core::JSON::IElement>& object)
            {
                if (object.IsValid() == true) {
                    string text;

                    object->ToString(text);

                    _text = Core::ToString(text);
                }
            }
            ~SocketFlow() = default;

        public:
            inline const char* Data() const
            {
                return (_text.c_str());
            }
            inline uint16_t Length() const
            {
                return (static_cast<uint16_t>(_text.length()));
            }

        private:
            std::string _text;
        };
        class TextFlow {
        public:
            TextFlow(TextFlow&&) = delete;
            TextFlow(const TextFlow&) = delete;
            TextFlow& operator=(TextFlow&&) = delete;
            TextFlow& operator=(const TextFlow&) = delete;

            TextFlow(const string& text)
                : _text(Core::ToString(text))
            {
            }
            ~TextFlow() = default;

        public:
            inline const char* Data() const
            {
                return (_text.c_str());
            }
            inline uint16_t Length() const
            {
                return (static_cast<uint16_t>(_text.length()));
            }

        private:
            std::string _text;
        };

        class Service : public IShell::ICOMLink, public IShell::IConnectionServer, public PluginHost::Service {
        public:
            enum mode {
                CONFIGURED,
                CLONED,
                DYNAMIC
            };

            using Services = std::unordered_map<string, Service*>;

        private:
            using BaseClass = PluginHost::Service;
            using Jobs = Core::ThrottleQueueType<Core::ProxyType<Core::IDispatch>, ServiceMap&>;
            class Composit : public PluginHost::ICompositPlugin::ICallback, public PluginHost::IStateControl::INotification {
            public:
                Composit() = delete;
                Composit(Composit&&) = delete;
                Composit(const Composit&&) = delete;
                Composit& operator=(Composit&&) = delete;
                Composit& operator=(const Composit&&) = delete;

                Composit(Service& parent)
                    : _parent(parent)
                    , _adminLock()
                    , _composit(nullptr)
                    , _plugins() {
                }
                ~Composit() override {
                    ASSERT(_plugins.empty() == true);
                    ASSERT(_composit == nullptr);
                }

            public:
                void AcquireInterfaces(IPlugin* plugin) {
                    _composit = plugin->QueryInterface<ICompositPlugin>();
                    if (_composit != nullptr) {
                        // Seems this is a plugin that can be a composition of more plugins..
                        _composit->Callback(this);
                    }
                }
                void ReleaseInterfaces() {
                    if (_composit != nullptr) {
                        _composit->Callback(nullptr);
                        _composit->Release();
                        _composit = nullptr;
                    }
                }
                bool IsEmpty() const {
                    return (_plugins.empty());
                }
                template<typename ACTION>
                void Visit(ACTION&& action) {
                    const string callsign = _parent.Callsign();
                    _adminLock.Lock();
                    for (std::pair<const string, PluginHost::IShell*>& entry : _plugins) {
                        action(callsign + PluginHost::ICompositPlugin::Delimiter + entry.first, entry.second);
                    }
                    _adminLock.Unlock();
                }
                template<typename ACTION>
                void Visit(ACTION&& action) const {
                    const string callsign = _parent.Callsign();
                    _adminLock.Lock();
                    for (const std::pair<const string, PluginHost::IShell*>& entry : _plugins) {
                        action(callsign + PluginHost::ICompositPlugin::Delimiter + entry.first, entry.second);
                    }
                    _adminLock.Unlock();
                }
                Core::ProxyType<PluginHost::IShell> Source(const string& name) {
                    Core::ProxyType<PluginHost::IShell> result;

                    _adminLock.Lock();
                    Shells::iterator index(_plugins.find(name));
                    if (index != _plugins.end()) {
                        result = Core::ProxyType<PluginHost::IShell>(static_cast<Core::IReferenceCounted&>(*(index->second)), *(index->second));
                    }
                    _adminLock.Unlock();

                    return (result);
                }
                void Created(const string& callsign, IShell* plugin) override {
                    const string link = _parent.Callsign();

                    _adminLock.Lock();

                    Shells::iterator index(_plugins.find(callsign));

                    ASSERT(index == _plugins.end());

                    bool report = (index == _plugins.end());

                    if (report == true) {
                        _plugins.emplace(std::piecewise_construct,
                            std::make_tuple(callsign),
                            std::make_tuple(plugin));
                        TRACE(Activity, (_T("LinkPlugin [%s], added composit plugin [%s]"), link.c_str(), callsign.c_str()));
                    }
                    _adminLock.Unlock();

                    if (report == true) {
                        _parent._administrator.Created(link + PluginHost::ICompositPlugin::Delimiter + callsign, plugin);
                    }
                }
                void Destroy(const string& callsign, IShell* plugin) override {
                    const string link = _parent.Callsign();

                    _adminLock.Lock();

                    Shells::iterator index(_plugins.find(callsign));

                    ASSERT(index != _plugins.end());

                    bool report = (index != _plugins.end());

                    if (report == true) {
                        _plugins.erase(index);
                        TRACE(Activity, (_T("LinkPlugin [%s], removed composit plugin [%s]"), link.c_str(), callsign.c_str()));
                    }
                    _adminLock.Unlock();

                    if (report == true) {
                        _parent._administrator.Destroy(link + PluginHost::ICompositPlugin::Delimiter + callsign, plugin);
                    }
                }
                void Activated(const string& callsign, PluginHost::IShell* plugin) override {
                    const string link = _parent.Callsign();
                    ASSERT(_plugins.find(callsign) != _plugins.end());
                    ASSERT(plugin != nullptr);
                    _parent._administrator.Activated(link + PluginHost::ICompositPlugin::Delimiter + callsign, plugin);
                }
                void Deactivated(const string& callsign, PluginHost::IShell* plugin) override {
                    const string link = _parent.Callsign();
                    ASSERT(_plugins.find(callsign) != _plugins.end());
                    ASSERT(plugin != nullptr);
                    _parent._administrator.Deactivated(link + PluginHost::ICompositPlugin::Delimiter + callsign, plugin);
                }
                void Unavailable(const string& callsign, PluginHost::IShell* plugin) override {
                    const string link = _parent.Callsign();
                    ASSERT(_plugins.find(callsign) != _plugins.end());
                    ASSERT(plugin != nullptr);
                    _parent._administrator.Unavailable(link + PluginHost::ICompositPlugin::Delimiter + callsign, plugin);
                }
                void StateChange(const IStateControl::state state) override {
                    _parent._administrator.StateControlStateChange(_parent.Callsign(), state);
                }
                BEGIN_INTERFACE_MAP(Composit)
                    INTERFACE_ENTRY(PluginHost::ICompositPlugin::ICallback)
                    INTERFACE_ENTRY(PluginHost::IStateControl::INotification)
                END_INTERFACE_MAP

            private:
                Service& _parent;
                mutable Core::CriticalSection _adminLock;
                ICompositPlugin* _composit;
                Shells _plugins;
            };
            class ExternalAccess : public RPC::Communicator {
            public:
                ExternalAccess() = delete;
                ExternalAccess(ExternalAccess&&) = delete;
                ExternalAccess(const ExternalAccess&) = delete;
                ExternalAccess& operator=(const ExternalAccess&) = delete;

                ExternalAccess(
                    const Core::NodeId& sourceNode,
                    const string& proxyStubPath,
                    const Core::ProxyType<RPC::InvokeServer>& handler,
                    const string& sourceName)
                    : RPC::Communicator(sourceNode, proxyStubPath, Core::ProxyType<Core::IIPCServer>(handler), sourceName.c_str())
                    , _plugin(nullptr) {
                }
                ~ExternalAccess() override = default;

            public:
                void SetInterface(Core::IUnknown* plugin) {
                    ASSERT((_plugin == nullptr) ^ (plugin == nullptr));
                    _plugin = plugin;
                }

            private:
                // Called by the communicator when an external client asks for an interface. Reads _plugin without a lock.
                // _plugin is set on activation, before the external endpoint is opened, and cleared on deactivation, after
                // it is closed. Already connected clients can still reach this method while _plugin is being cleared and
                // it is released. That window is accepted; locking here would hold a lock across a call into plugin code
                // (QueryInterface), risking a deadlock with deactivation.
                void* Acquire(const string& /* className */, const uint32_t interfaceId, const uint32_t /* versionId */) override {
                    ASSERT(interfaceId >= RPC::IDS::ID_EXTERNAL_INTERFACE_OFFSET);
                    ASSERT(_plugin != nullptr);
                    return (interfaceId >= RPC::IDS::ID_EXTERNAL_INTERFACE_OFFSET ? _plugin->QueryInterface(interfaceId) : nullptr);
                }
                void Dangling(Danglings&& proxies) override {
                    for (const std::pair<uint32_t, Core::IUnknown*>& entry : proxies) {
                        entry.second->Release();
                    };
                    proxies.clear();
                }

            private:
                Core::IUnknown* _plugin;
            };
            class Condition {
            private:
                enum state : uint8_t {
                    STATE_AND   = 0x00,
                    STATE_OR    = 0x01,
                    STATE_ERROR = 0x02,
                    STATE_OK    = 0x80
                };

            public:
                Condition() = delete;
                Condition(const Condition&) = delete;
                Condition& operator=(const Condition&) = delete;

                Condition(const bool ANDOperation, const Core::JSON::ArrayType<Core::JSON::EnumType<Thunder::Plugin::Configuration::subsystem>>& input)
                    : _events(0)
                    , _mask(0)
                    , _state(ANDOperation ? state::STATE_AND : state::STATE_OR)
                {
                    Core::JSON::ArrayType<Core::JSON::EnumType<Thunder::Plugin::Configuration::subsystem>>::ConstIterator index(input.Elements());

                    while (index.Next() == true) {
                        AddBit(static_cast<uint32_t>(index.Current().Value()));
                    }

                    if (_mask == 0) {
                        _state = static_cast<state>(_state | state::STATE_OK);
                    }
                }
                ~Condition() = default;

            public:
                bool IsValid() const {
                    return (_state != state::STATE_ERROR);
                }
                bool IsMet() const
                {
                    return ((_state & state::STATE_OK) != 0);
                }
                bool Load(const std::vector<Plugin::subsystem>& input) {
                    for (const Plugin::subsystem& entry : input) {
                        AddBit(static_cast<uint32_t>(entry));
                    }

                    _state = static_cast<state>(_mask == 0 ? (_state | state::STATE_OK) : (_state & (~state::STATE_OK)));

                    return (IsValid());
                }
                inline bool Evaluate(const uint32_t subsystems)
                {
                    bool changed = false;

                    if (_mask != 0) {
                        bool compliant;

                        switch (_state & 0x03) {
                        case state::STATE_AND: compliant = (((subsystems & _mask) ^ _events) == 0);       break;
                        case state::STATE_OR:  compliant = (((subsystems & _mask) ^ _events) != _events); break;
                        default: compliant = false; break;
                        }

                        if (compliant ^ IsMet()) {
                            changed = true;
                            _state = static_cast<state>(_state ^ state::STATE_OK);
                        }
                    }

                    return (changed);
                }
                inline uint32_t Delta(const uint32_t currentSet)
                {
                    return ((currentSet & _mask) ^ _events);
                }
            private:
                void AddBit(const uint32_t input) {

                    uint32_t bitNr = input;

                    if (bitNr >= ISubSystem::NEGATIVE_START) {
                        // Its a NOT value, so this bit should *not* be set and this 0
                        bitNr -= ISubSystem::NEGATIVE_START;
                        ASSERT(bitNr < 32);

                        ASSERT_VERBOSE(((_state & 0x1) == state::STATE_OR), "Must not use NOT_ in preconditions (subsystem 0x%08x)", input);

                        // Make sure the event is only set once (POSITIVE or NEGATIVE)
                        if ((((_mask & (1u << bitNr)) != 0) && ((_events & (1u << bitNr)) != 0)) || ((_state & 0x1) != state::STATE_OR)) {
                            _state = STATE_ERROR;
                        }
                    }
                    else {
                        ASSERT_VERBOSE(((_state & 0x1) == state::STATE_AND), "Must only use NOT_ in terminations (subsystem 0x%08x)", input);
                        ASSERT(bitNr < 32);

                        // Make sure the event is only set once (POSITIVE or NEGATIVE)
                        if ((((_mask & (1u << bitNr)) != 0) && ((_events & (1u << bitNr)) == 0)) || ((_state & 0x1) != state::STATE_AND)) {
                            _state = STATE_ERROR;
                        }
                        else {
                            _events |= (1u << bitNr);
                        }
                    }

                    // This bit should be taken into account if we check the condition
                    _mask |= 1u << bitNr;
                }

            private:
                uint32_t _events;
                uint32_t _mask;
                state _state;
            };
            class ControlData {
            public:
                ControlData() = delete;
                ControlData(ControlData&&) = delete;
                ControlData(const ControlData&) = delete;
                ControlData& operator=(ControlData&&) = delete;
                ControlData& operator=(const ControlData&) = delete;

                ControlData(const uint8_t maxRequests)
                    : _isExtended(false)
                    , _readFromConfig(false)
                    , _maxRequests(maxRequests)
                    , _major(~0)
                    , _minor(~0)
                    , _patch(~0)
                    , _module()
                    , _precondition()
                    , _termination()
                    , _control()
                    , _versionHash() {
                }
                ~ControlData() = default;

                ControlData& operator=(const Plugin::Config& config) {
                    _readFromConfig = true;
                    _precondition.clear();
                    Core::JSON::ArrayType<Core::JSON::EnumType<Plugin::Configuration::subsystem>>::ConstIterator precondition(config.Precondition.Elements());
                    while (precondition.Next() == true) {
                        _precondition.emplace_back(static_cast<PluginHost::ISubSystem::subsystem>(precondition.Current().Value()));
                    }

                    _termination.clear();
                    Core::JSON::ArrayType<Core::JSON::EnumType<Plugin::Configuration::subsystem>>::ConstIterator termination(config.Termination.Elements());
                    while (termination.Next() == true) {
                        _termination.emplace_back(static_cast<PluginHost::ISubSystem::subsystem>(termination.Current().Value()));
                    }

                    _control.clear();
                    Core::JSON::ArrayType<Core::JSON::EnumType<Plugin::Configuration::subsystem>>::ConstIterator control(config.Control.Elements());
                    while (control.Next() == true) {
                        _control.emplace_back(static_cast<PluginHost::ISubSystem::subsystem>(control.Current().Value()));
                    }

                    return (*this);
                }

                ControlData& operator=(const Core::IService* info) {
                    if (info != nullptr) {
                        const Core::IService* runner(info);
                        const Plugin::IMetadata* extended(nullptr);

                        while ((extended == nullptr) && (runner != nullptr)) {
                            extended = dynamic_cast<const Plugin::IMetadata*>(runner->Info());
                            runner = runner->Next();
                        }

                        if (extended == nullptr) {
                            const Core::IService::IMetadata* base(info->Info());
                            if (base != nullptr) {
                                _major = base->Major();
                                _minor = base->Minor();
                                _patch = base->Patch();
                                _module = base->Module();
                            }
                        }
                        else {
                            _isExtended = true;
                            _major = extended->Major();
                            _minor = extended->Minor();
                            _patch = extended->Patch();
                            _module = extended->Module();
                            _precondition = extended->Precondition();
                            _termination = extended->Termination();
                            _control = extended->Control();
                        }
                    }
                    return (*this);
                }

            public:
                uint8_t MaxRequests() const {
                    return (_maxRequests);
                }
                bool IsExtended() const {
                    return (_isExtended);
                }
                bool ReadFromConfig() const {
                    return (_readFromConfig);
                }
                bool IsValid() const {
                    return ((_major != static_cast<uint8_t>(~0)) && (_minor != static_cast<uint8_t>(~0)) && (_patch != static_cast<uint8_t>(~0)));
                }
                uint8_t Major() const {
                    return (_major);
                }
                uint8_t Minor() const {
                    return (_minor);
                }
                uint8_t Patch() const {
                    return (_patch);
                }
                const string&  Module() const {
                    return (_module);
                }
                const std::vector<PluginHost::ISubSystem::subsystem>& Precondition() const {
                    return (_precondition);
                }
                const std::vector<PluginHost::ISubSystem::subsystem>& Termination() const {
                    return (_termination);
                }
                const std::vector<PluginHost::ISubSystem::subsystem>& Control() const {
                    return (_control);
                }
                const string& Hash() const {
                    return (_versionHash);
                }
                void Hash(const string& hash) {
                    _versionHash = hash;
                }
                string ToString() const {
                    auto Subsystems = [](const std::vector<PluginHost::ISubSystem::subsystem>& list) {
                        string text;
                        for (const PluginHost::ISubSystem::subsystem& entry : list) {
                            if (text.empty() == false) {
                                text += _T(",");
                            }
                            text += Core::NumberType<uint32_t>(static_cast<uint32_t>(entry)).Text();
                        }
                        return (text);
                    };

                    return (Core::Format(_T("Version: %u.%u.%u, Module: %s, MaxRequests: %u, Extended: %s, Hash: %s, Precondition: [%s], Termination: [%s], Control: [%s]"),
                        static_cast<uint32_t>(_major), static_cast<uint32_t>(_minor), static_cast<uint32_t>(_patch),
                        _module.c_str(),
                        static_cast<uint32_t>(_maxRequests),
                        (_isExtended ? _T("true") : _T("false")),
                        _versionHash.c_str(),
                        Subsystems(_precondition).c_str(),
                        Subsystems(_termination).c_str(),
                        Subsystems(_control).c_str()));
                }

            private:
                bool _isExtended;
                bool _readFromConfig;
                uint8_t _maxRequests;
                uint8_t _major;
                uint8_t _minor;
                uint8_t _patch;
                string _module;
                std::vector<PluginHost::ISubSystem::subsystem> _precondition;
                std::vector<PluginHost::ISubSystem::subsystem> _termination;
                std::vector<PluginHost::ISubSystem::subsystem> _control;
                string _versionHash;
            };

            static Core::NodeId PluginNodeId(const PluginHost::Config& config, const Plugin::Config& plugin) {
                Core::NodeId result;
                if (plugin.Communicator.IsSet() == true) {
                    if (plugin.Communicator.IsNull() == true) {
                        // It should be derived from the Thunder communicator port..
                        Core::NodeId masterNode = config.Communicator();

                        if (masterNode.Type() != Core::NodeId::enumType::TYPE_DOMAIN) {
                            // It's not a path name, just take the same address but with a different port
                            static uint32_t nextPortId = 0;

                            result = Core::NodeId(masterNode);
                            result.PortNumber(masterNode.PortNumber() + static_cast<uint8_t>(Core::InterlockedIncrement(nextPortId) & 0xFF));
                        }
                        else {
                            // Its a domain socket, move the callsign in between and make that path part..
                            string pathName = Core::Directory::Normalize(Core::File::PathName(masterNode.HostName())) + plugin.Callsign.Value();
                            string fullName = pathName + '/' + Core::File::FileName(masterNode.HostName());

                            Core::Directory base(pathName.c_str());
                            if ((base.Exists() == true) || (base.Create() == true)) {
                                result = Core::NodeId(fullName.c_str(), Core::NodeId::enumType::TYPE_DOMAIN);
                            }
                        }
                    }
                    else {
                        result = Core::NodeId(plugin.Communicator.Value().c_str());
                    }
                }
                return (result);
            }

        public:
            Service() = delete;
            Service(Service&&) = delete;
            Service(const Service&) = delete;
            Service& operator=(Service&&) = delete;
            Service& operator=(const Service&) = delete;

            Service(const PluginHost::Config& server, const Plugin::Config& plugin, ServiceMap& administrator, const mode type, const Core::ProxyType<RPC::InvokeServer>& handler)
                : PluginHost::Service(plugin, server.WebPrefix(), server.PersistentPath(), server.DataPath(), server.VolatilePath())
                , _pluginHandling()
                , _queryInterfaceLock()
                , _handler(nullptr)
                , _extended(nullptr)
                , _webRequest(nullptr)
                , _webSocket(nullptr)
                , _textSocket(nullptr)
                , _rawSocket(nullptr)
                , _webSecurity(nullptr)
                , _jsonrpc(nullptr)
                , _stateControl(nullptr)
                , _reason(IShell::reason::SHUTDOWN)
                , _precondition(true, plugin.Precondition)
                , _termination(false, plugin.Termination)
                , _activity(0)
                , _connection(nullptr)
                , _lastId(0)
                , _metadata(plugin.Throttle.IsSet() ? plugin.Throttle.Value() : server.Throttle())
                , _library()
                , _external(PluginNodeId(server, plugin), server.ProxyStubPath(), handler, '/' + Callsign())
                , _administrator(administrator)
                , _composit(*this)
                , _jobs(administrator)
                , _type(type)
            {
                _jobs.Slots(_metadata.MaxRequests());
            }
            ~Service() override
            {
                Deactivate(IShell::SHUTDOWN);

                ASSERT(_handler == nullptr);
                ASSERT(_extended == nullptr);
                ASSERT(_webRequest == nullptr);
                ASSERT(_webSocket == nullptr);
                ASSERT(_textSocket == nullptr);
                ASSERT(_rawSocket == nullptr);
                ASSERT(_webSecurity == nullptr);
                ASSERT(_jsonrpc == nullptr);
                ASSERT(_stateControl == nullptr);
                ASSERT(_connection == nullptr);
            }

        public:
            static void Initialize()
            {
                _missingHandler->ErrorCode = Web::STATUS_SERVICE_UNAVAILABLE;
                _missingHandler->Message = _T("The requested service is not loaded.");

                _unavailableHandler->CacheControl = _T("no-cache, private, no-store, must-revalidate, max-stale=0, post-check=0, pre-check=0");
                _unavailableHandler->ErrorCode = Web::STATUS_GONE;
                _unavailableHandler->Message = _T("The requested service is currently in the deactivated mode.");
            }

        public:
            inline mode Type() const {
                return (_type);
            }
            inline const RPC::Communicator& COMServer() const {
                return (_external);
            }
            inline void Submit(Core::ProxyType<Core::IDispatch>&& job) {
                _jobs.Push(std::move(job));
            }
            inline const std::vector<PluginHost::ISubSystem::subsystem>& SubSystemControl() const {
                return (_metadata.Control());
            }
            inline const string& VersionHash() const
            {
                return (_metadata.Hash());
            }
            // Reads _handler without a lock. Only safe if the caller knows the plugin cannot be activated
            // or deactivated concurrently, e.g. when the activation state is guaranteed to be stable for the duration of the call.
            template <typename CLASSTYPE>
            inline CLASSTYPE* ClassType()
            {
                return (dynamic_cast<CLASSTYPE*>(_handler));
            }
            inline bool WebRequestSupported() const
            {
                return (_webRequest != nullptr);
            }
            inline bool WebSocketSupported() const
            {
                return (_webSocket != nullptr);
            }
            inline bool TextSocketSupported() const
            {
                return (_textSocket != nullptr);
            }
            inline bool RawChannelSupported() const
            {
                return (_rawSocket != nullptr);
            }
            inline bool Attach(PluginHost::Channel& channel) {
                bool attached = true;

                if (_extended != nullptr) {
                    attached = _extended->Attach(channel);
                }
                return (attached);
            }
            inline void Detach(PluginHost::Channel& channel) {
                if (_extended != nullptr) {
                    _extended->Detach(channel);
                }
            }
            bool Update(const Plugin::Config& config)
            {
                bool succeeded = false;

                Lock();

                if (State() == DEACTIVATED) {
                    // Start by updating the config
                    Update(config);

                    TRACE(Activity, (_T("Updated plugin [%s]:[%s]"), PluginHost::Service::Configuration().ClassName.Value().c_str(), PluginHost::Service::Configuration().Callsign.Value().c_str()));
                    succeeded = true;
                }

                Unlock();

                return (succeeded);
            }
            void Destroy()
            {
                Lock();

                // It's reference counted, so just take it out of the list, state to DESTROYED
                // Also unsubscribe all subscribers. They need to go..
                State(DESTROYED);

                Unlock();

                _administrator.Destroyed(Callsign(), this);
            }

            // The service might be still alive and refered to in the request/links but they will
            // not trigger any reuests internally, oly for the destroy we require everything to be killed...
            inline void Inbound(Web::Request& request)
            {
                Lock();

                if ((_webRequest != nullptr) && (IsActive() == true)) {
                    _webRequest->Inbound(request);
                }

                Unlock();
            }
            Core::ProxyType<Core::JSON::IElement> Inbound(const string& identifier) override
            {
                Core::ProxyType<Core::JSON::IElement> result;
                Lock();

                if ((_webSocket != nullptr) && (IsActive() == true)) {
                    result = _webSocket->Inbound(identifier);
                }

                Unlock();

                return (result);
            }
            inline Core::ProxyType<Web::Response> Evaluate(const Request& request, const bool loopbackConnection)
            {
                Core::ProxyType<Web::Response> result;

                Lock();

                if (IsActive() == false) {
                    result = _unavailableHandler;
                } else if (IsWebServerRequest(request.Path) == true) {
                    result = IFactories::Instance().Response();
                    FileToServe(request, *result, false);
                } else if (request.Verb == Web::Request::HTTP_OPTIONS) {

                    result = IFactories::Instance().Response();

                    TRACE_L1("Filling the Options on behalf of: %s", request.Path.c_str());

                    result->ErrorCode = Web::STATUS_NO_CONTENT;
                    result->Message = _T("No Content"); // Core::EnumerateType<Web::WebStatus>(_optionResponse->ErrorCode).Text();
                    result->Allowed = request.AccessControlMethod.Value();
                    result->AccessControlMethod = Request::HTTP_GET | Request::HTTP_POST | Request::HTTP_PUT | Request::HTTP_DELETE;
                    SetAccessControlOrigin(loopbackConnection, request, *result);
                    result->AccessControlHeaders = _T("Content-Type");

                    // This will last for an hour, try again after an hour :-)
                    result->AccessControlMaxAge = 60 * 60;

                    result->Date = Core::Time::Now();
                } else if (WebRequestSupported() == false) {
                    result = _missingHandler;
                }

                Unlock();

                return (result);
            }
            inline Core::ProxyType<Web::Response> Process(const Web::Request& request)
            {
                Core::ProxyType<Web::Response> result;

                Lock();

                if ((_webRequest != nullptr) && (IsActive() == true)) {
                    IWeb* service(_webRequest);
                    service->AddRef();
                    Unlock();

                    #if THUNDER_RUNTIME_STATISTICS
                    IncrementProcessedRequests();
                    #endif

                    Core::InterlockedIncrement(_activity);
                    result = service->Process(request);
                    Core::InterlockedDecrement(_activity);

                    service->Release();
                } else {
                    Unlock();
                }

                return (result);
            }
            Core::ProxyType<Core::JSONRPC::Message> Invoke(const uint32_t channelId, const string& token, const Core::JSONRPC::Message& message)
            {
                Core::ProxyType<Core::JSONRPC::Message> response;

                Lock();

                if ( (_jsonrpc == nullptr) || (IsActive() == false) ) {
#ifdef HIBERNATE_SUPPORT_ENABLED
                    const bool isHibernated = IsHibernated();
#endif
                    Unlock();

                    response = Core::ProxyType<Core::JSONRPC::Message>(IFactories::Instance().JSONRPC());
                    response->Id = message.Id;

#ifdef HIBERNATE_SUPPORT_ENABLED
                    response->Error.SetError(isHibernated == true? Core::ERROR_HIBERNATED : Core::ERROR_UNAVAILABLE);
#else
                    response->Error.SetError(Core::ERROR_UNAVAILABLE);
#endif
                }
                else {
                    Unlock();

                    #if THUNDER_RUNTIME_STATISTICS
                    IncrementProcessedRequests();
                    #endif

                    Core::InterlockedIncrement(_activity);
                    string output;
#ifdef __W3C_TRACE_CONTEXT__
                    Core::JobContext& jobContext = Core::JobContext::Instance();
                    jobContext.TraceContextW3C().ClearTraceContext();
                    if (message.traceparent.IsSet() == true) {
                        jobContext.TraceContextW3C().TraceParent(message.traceparent.Value());
                    }
                    if (message.tracestate.IsSet() == true) {
                        jobContext.TraceContextW3C().TraceState(message.tracestate.Value());
                    }
#endif
                    uint32_t result = _jsonrpc->Invoke(channelId, message.Id.Value(), token, message.Designator.Value(), message.Parameters.Value(), output);

                    if ( (result != static_cast<uint32_t>(~0)) && ( (message.Id.IsSet()) || (result != Core::ERROR_NONE) ) )  {

                        response = IFactories::Instance().JSONRPC();

                        if (message.Id.IsSet()) {
                            response->Id = message.Id.Value();
                        }

                        if (result == Core::ERROR_NONE) {
                            if (output.empty() == true) {
                                response->Result.Null(true);
                            }
                            else {
                                response->Result = output;
                            }
                        }
                        else {
                            response->Error.SetError(result);

                            if (output.empty() == false) {
                                Core::OptionalType<Core::JSON::Error> report;
                                Core::JSONRPC::Message::Info error;

                                error.FromString(output, report);

                                if ((report.IsSet() == false) && (error.IsSet() == true)) {
                                    if (error.Code.IsSet() == true) {
                                        response->Error.Code = error.Code;
                                    }
                                    if (error.Text.IsSet() == true) {
                                        response->Error.Text = error.Text;
                                    }
                                    if (error.Data.IsSet() == true) {
                                        response->Error.Data = error.Data;
                                    }
                                }
                                else {
                                    // Output doesn't seem to be rich error details, fallback to legacy text.
                                    response->Error.Text = output;
                                }
                            }
                        }
                    }

#ifdef __W3C_TRACE_CONTEXT__
                    jobContext.TraceContextW3C().ClearTraceContext();
#endif

                    Core::InterlockedDecrement(_activity);
                }

                return (response);
            }
            inline Core::ProxyType<Core::JSON::IElement> Inbound(const uint32_t ID, const Core::ProxyType<Core::JSON::IElement>& element)
            {
                Core::ProxyType<Core::JSON::IElement> result;

                Lock();

                if ((_webSocket != nullptr) && (IsActive() == true)) {
                    IWebSocket* service(_webSocket);
                    service->AddRef();
                    Unlock();

                    #if THUNDER_RUNTIME_STATISTICS
                    IncrementProcessedObjects();
                    #endif
                    Core::InterlockedIncrement(_activity);
                    result = service->Inbound(ID, element);
                    Core::InterlockedDecrement(_activity);

                    service->Release();
                } else {
                    Unlock();
                }

                return (result);
            }
            inline string Inbound(const uint32_t ID, const string& value)
            {
                string result;

                Lock();

                if ((_textSocket != nullptr) && (IsActive() == true)) {

                    ITextSocket* service(_textSocket);
                    service->AddRef();
                    Unlock();

                    Core::InterlockedIncrement(_activity);
                    result = service->Inbound(ID, value);
                    Core::InterlockedDecrement(_activity);

                    service->Release();
                } else {
                    Unlock();
                }

                return (result);
            }
            inline uint32_t Inbound(const uint32_t ID, const uint8_t data[], const uint16_t length)
            {
                uint32_t result = length;

                Lock();

                if ((_rawSocket != nullptr) && (IsActive() == true)) {
                    result = _rawSocket->Inbound(ID, data, length);
                }

                Unlock();

                return (result);
            }
            inline uint32_t Outbound(const uint32_t ID, uint8_t data[], const uint16_t length) const
            {
                uint32_t result = 0;

                Lock();

                if ((_rawSocket != nullptr) && (IsActive() == true)) {
                    result = _rawSocket->Outbound(ID, data, length);
                }

                Unlock();

                return (result);
            }
            inline void GetMetadata(Metadata::Service& metaData) const
            {
                PluginHost::Service::GetMetadata(metaData);

                _pluginHandling.Lock();

                if (_metadata.Major() != static_cast<uint8_t>(~0)) {
                    metaData.ServiceVersion.Major = _metadata.Major();
                }
                if (_metadata.Minor() != static_cast<uint8_t>(~0)) {
                    metaData.ServiceVersion.Minor = _metadata.Minor();
                }
                if (_metadata.Patch() != static_cast<uint8_t>(~0)) {
                    metaData.ServiceVersion.Patch = _metadata.Patch();
                }
                if (_metadata.Hash().empty() == false) {
                    metaData.ServiceVersion.Hash = _metadata.Hash();
                }
                if (_metadata.IsValid() == true) {
                    metaData.Module = string(_metadata.Module());
                }
                Details::AppendSubsystemMetadata(metaData, _metadata.ReadFromConfig(), _metadata.Precondition(), _metadata.Termination(), _metadata.Control());

                _pluginHandling.Unlock();
            }
            inline void Evaluate()
            {
                Lock();

                uint32_t subsystems = _administrator.SubSystemInfo().Value();

                IShell::state current(State());

                // Active or not, update the condition state !!!!
                if ((_precondition.Evaluate(subsystems) == true) && (current == IShell::PRECONDITION)) {
                    if (_precondition.IsMet() == true) {

                        Unlock();

                        Activate(_reason);

                        Lock();
                    }
                }

                if ((_termination.Evaluate(subsystems) == true) && (current == IShell::ACTIVATED)) {
                    if (_termination.IsMet() == false) {

                        Unlock();

                        Deactivate(IShell::CONDITIONS);

                        Lock();
                    }
                }

                Unlock();
            }
            inline bool PostMortemAllowed(PluginHost::IShell::reason why) const {
                return (_administrator.Configuration().PostMortemAllowed(why));
            }
            inline void Pop(){
                _jobs.Pop();
            }
 
            uint32_t Submit(const uint32_t id, const Core::ProxyType<Core::JSON::IElement>& response) override;
            ISubSystem* SubSystems() override;
            void Notify(const string& event, const string& message) override;
            void* QueryInterface(const uint32_t id, const bool asIUnknown = false) override;
            void* QueryInterfaceByCallsign(const uint32_t id, const string& name) override;
            template <typename REQUESTEDINTERFACE>
            REQUESTEDINTERFACE* QueryInterface()
            {
                void* baseInterface(Service::QueryInterface(REQUESTEDINTERFACE::ID));

                if (baseInterface != nullptr) {
                    return (reinterpret_cast<REQUESTEDINTERFACE*>(baseInterface));
                }

                return (nullptr);
            }
            template <typename REQUESTEDINTERFACE>
            const REQUESTEDINTERFACE* QueryInterface() const
            {
                const void* baseInterface(const_cast<Service*>(this)->QueryInterface(REQUESTEDINTERFACE::ID));

                if (baseInterface != nullptr) {
                    return (reinterpret_cast<const REQUESTEDINTERFACE*>(baseInterface));
                }

                return (nullptr);
            }
 
            void Register(IPlugin::INotification* sink, const Core::OptionalType<string>& callsign) override;
            void Unregister(IPlugin::INotification* sink, const Core::OptionalType<string>& callsign) override;
            void Register(IPlugin::INotification* sink, const uint32_t interface_id) override;
            void Unregister(IPlugin::INotification* sink, const uint32_t interface_id) override;
            void Register(IPlugin::INotificationExtended* sink, const Core::OptionalType<string>& callsign) override;
            void Unregister(IPlugin::INotificationExtended* sink, const Core::OptionalType<string>& callsign) override;
            void Register(IPlugin::INotificationExtended* sink, const uint32_t interface_id) override;
            void Unregister(IPlugin::INotificationExtended* sink, const uint32_t interface_id) override;

            string Model() const override {
                return (_administrator.Configuration().Model());
            }
            bool Background() const override {
                return (_administrator.Configuration().Background());
            }
            string Accessor() const override {
                return (_administrator.Configuration().URL() + "/" + PluginHost::Service::Configuration().Callsign.Value());
            }
            string ProxyStubPath () const override {
                return (_administrator.Configuration().ProxyStubPath());
            }
            string SystemPath() const override {
                return (_administrator.Configuration().SystemPath());
            }
            virtual string ExtensionPath() const
            {
                return string();
            }
            string PluginPath() const override
            {
                return (_administrator.Configuration().AppPath() + _T("Plugins/"));
            }
            string HashKey() const override {
                return (_administrator.Configuration().HashKey());
            }
            string Substitute(const string& input) const override {
                return (_administrator.Configuration().Substitute(input, PluginHost::Service::Configuration()));
            }
            Core::hresult Metadata(string& info /* @out */) const override {
                Metadata::Service result;
                GetMetadata(result);
                result.ToString(info);
                return (Core::ERROR_NONE);
            }
            void* Instantiate(RPC::Object& object, const uint32_t waitTime, uint32_t& sessionId) override
            {
                ASSERT(_connection == nullptr);

                void* result(_administrator.Instantiate(object, waitTime, sessionId, DataPath(), PersistentPath(), VolatilePath(), ExtensionPath(), _administrator.Configuration().LinkerPluginPaths()));

                if (result != nullptr) {
                    _connection = _administrator.RemoteConnection(sessionId);
                }

                return (result);
            }
            void Register(RPC::IRemoteConnection::INotification* sink) override
            {
                _administrator.Register(sink);
            }
            void Unregister(const RPC::IRemoteConnection::INotification* sink) override
            {
                _administrator.Unregister(sink);
            }
            void Register(IShell::IConnectionServer::INotification* sink) override
            {
                _administrator.Register(sink);
            }
            void Unregister(const IShell::IConnectionServer::INotification* sink) override
            {
                _administrator.Unregister(sink);
            }
            void Register(IShell::ICOMLink::INotification* sink) override
            {
                _administrator.Register(sink);
            }
            void Unregister(const IShell::ICOMLink::INotification* sink) override
            {
                _administrator.Unregister(sink);
            }
            RPC::IRemoteConnection* RemoteConnection(const uint32_t connectionId) override
            {
                return (_administrator.RemoteConnection(connectionId));
            }

            // Methods to Activate and Deactivate the aggregated Plugin to this shell.
            // These are Blocking calls!!!!!
            Core::hresult Activate(const reason) override;
            Core::hresult Deactivate(const reason) override;
            Core::hresult Unavailable(const reason) override;

            Core::hresult Hibernate(const uint32_t timeout = 10000 /*ms*/) override;

            uint32_t Suspend(const reason why);
            uint32_t Resume(const reason why);

            reason Reason() const override
            {
                return (_reason);
            }

            void LoadMetadataFromConfig() {
                _metadata = Configuration();
            }
            void LoadMetadata() {
                const string locator(PluginHost::Service::Configuration().Locator.Value());
                if (locator.empty() == false) {
                    Core::Library loadedLib;
                    const Core::IService* service(LoadLibrary(locator, loadedLib));
                    if (service != nullptr) {
                        ASSERT (loadedLib.IsLoaded() == true);
                        Core::System::ModuleBuildRefImpl moduleBuildRef(reinterpret_cast<Core::System::ModuleBuildRefImpl>(loadedLib.LoadFunction(_T("ModuleBuildRef"))));
                        if (moduleBuildRef != nullptr) {
			    _metadata.Hash(moduleBuildRef());
                        }
                        _metadata = service;
                        if (_metadata.IsValid() == true) {
                            _precondition.Load(_metadata.Precondition());
                            _termination.Load(_metadata.Termination());
                        }
                    }
                }
            }
            
            Composit& Composits() {
                return (_composit);
            }

            const Composit& Composits() const {
                return (_composit);
            }

            virtual bool Cloneable() const
            {
                return true;
            }

            virtual bool AllowedHibernate() const
            {
                return true;
            }

            virtual bool AllowedUnavailable() const
            {
                return true;
            }

            virtual bool PriorityStart() const
            {
                return false;
            }

             virtual bool AutoActivationAlwaysEnabled() const
            {
                return false;
            }

        private:

#ifdef HIBERNATE_SUPPORT_ENABLED
            uint32_t Wakeup(const uint32_t timeout = HIBERNATE_WAKEUP_TIMEOUT);
            uint32_t HibernateChildren(const pid_t parentPID, const uint32_t timeout);
            uint32_t WakeupChildren(const pid_t parentPID, const uint32_t timeout);
#endif

        public: // do not restrict visibility for a virtual in a derived class

            RPC::IStringIterator* GetLibrarySearchPaths(const string& locator) const override
            {
                const std::vector<string>& configuredPaths = _administrator.Configuration().LinkerPluginPaths();
                const std::vector<string> defaultPaths{ DataPath(), PersistentPath(), SystemPath(), PluginPath() };
                const std::vector<string>& roots = (configuredPaths.empty() == false ? configuredPaths : defaultPaths);
                std::vector<string> searchPaths(PluginHost::Service::BuildLibrarySearchPaths(PluginHost::Service::Configuration().SystemRootPath, locator, roots));

                if ((locator.empty() == false) && (searchPaths.empty() == true)) {
                    SYSLOG(Logging::Error, (_T("Rejected plugin locator outside configured library search paths: '%s'"), locator.c_str()));
                }

                return (Core::ServiceType<RPC::StringIterator>::Create<RPC::IStringIterator>(searchPaths));
            }

        private:
            const Core::IService* LoadLibrary(const string& name, Core::Library& library) {
                Core::IService* result(nullptr);
                string lastError;
                string lastPath;

                RPC::IStringIterator* all_paths = GetLibrarySearchPaths(name);
                ASSERT(all_paths != nullptr);

                string element;
                while((all_paths->Next(element) == true) && (result == nullptr)) {

                    TRACE_L1("attempting to load library %s", element.c_str());

                    Core::File libraryToLoad(element);

                    if (libraryToLoad.Exists() == true) {
                        lastPath = element;

                        // Loading a library, in the static initializers, might register Service::Metadata structures. As
                        // the dlopen has a process wide system lock, make sure that the, during open used lock of the
                        // ServiceAdministrator, is already taken before entering the dlopen. This can only be achieved
                        // by forwarding this call to the ServiceAdministrator, so please so...
                        Core::Library newLib(element.c_str());

                        if (newLib.IsLoaded() == true) {

                            Core::System::GetModuleServicesImpl moduleServiceMetadata = reinterpret_cast<Core::System::GetModuleServicesImpl>(newLib.LoadFunction(_T("GetModuleServices")));
                            if (moduleServiceMetadata != nullptr) {
                                result = moduleServiceMetadata();
                                if (result != nullptr) {
                                    library = std::move(newLib);
                                } else {
                                    lastError = _T("GetModuleServices returned no service metadata");
                                }
                            } else {
                                lastError = newLib.Error().empty() == false ? newLib.Error() : _T("GetModuleServices symbol missing");
                            }
                        } else {
                            lastError = newLib.Error().empty() == false ? newLib.Error() : _T("Library load failed");
                        }
                    }
                }
                all_paths->Release();

                if (result == nullptr) {
                    if (lastPath.empty() == false) {
                        SYSLOG(Logging::Startup, (_T("Loading library [%s] for plugin [%s] failed. Candidate [%s], error [%s]"),
                            name.c_str(), Callsign().c_str(), lastPath.c_str(), lastError.c_str()));
                    } else {
                        SYSLOG(Logging::Startup, (_T("Loading library [%s] for plugin [%s] failed: no library candidate found"),
                            name.c_str(), Callsign().c_str()));
                    }
                }

                return (result);
            }

            void AcquireInterfaces()
            {
                ASSERT((State() == DEACTIVATED) || (State() == PRECONDITION));

                IPlugin* newIF = nullptr;
                const Plugin::Config& config(PluginHost::Service::Configuration());
                const string locator(config.Locator.Value());
                const string classNameString(config.ClassName.Value());
                const TCHAR* className(classNameString.c_str());
                uint32_t version(static_cast<uint32_t>(~0));

                if (locator.empty() == true) {
		    // This is only allowed for the Controller! So we need to search in our own
		    // process space..
                    const Core::IService* loader = Core::System::GetModuleServices();

                    // Now lets see if we can find what we need to instantiate..
                    if (loader == nullptr) {
                        ErrorMessage(_T("Application does not expose an IService interface"));
                    }
		    else {
                        newIF = Core::ServiceAdministrator::Instance().Core::ServiceAdministrator::Instance().Instantiate<IPlugin>(loader, className, version);
                        if (newIF == nullptr) {
                            ErrorMessage(_T("local class definitions/version does not exist"));
			}
                    }
                } 
                else if ((config.Root.IsSet() == true) && (config.Root.Mode.Value() != Plugin::Config::RootConfig::ModeType::OFF)) {
                    uint32_t pid;
                    RPC::Object definition(locator,
                        classNameString,
                        Callsign(),
                        IPlugin::ID,
                        version,
                        config.Root.User.Value(),
                        config.Root.Group.Value(),
                        config.Root.Threads.Value(),
                        config.Root.Priority.Value(),
                        config.Root.HostType(),
                        SystemRootPath(),
                        config.Root.RemoteAddress.Value(),
                        config.Root.Configuration.Value(),
                        config.Root.Environment());

                    newIF = reinterpret_cast<IPlugin*>(Instantiate(definition, _administrator.Configuration().OutOfProcessWaitTime(), pid));
                    if (newIF == nullptr) {
                        ErrorMessage(_T("could not start the plugin in a detached mode"));
                    }
                }
                else {
                    Core::Library library;
                    const Core::IService* loader(LoadLibrary(locator.c_str(), library));
                    if ( loader == nullptr) {
                        ErrorMessage(_T("Library could not be loaded!"));
                    }
                    else {
                        ASSERT(library.IsLoaded() == true);
                        if ((newIF = Core::ServiceAdministrator::Instance().Instantiate<IPlugin>(loader, className, version)) == nullptr) {
                            ErrorMessage(_T("class definitions/version does not exist"));
                        }
			else {
			    _library = std::move(library);
			}
                    }
                }

                if (newIF != nullptr) {
                    _extended = newIF->QueryInterface<IPluginExtended>();
                    _webRequest = newIF->QueryInterface<IWeb>();
                    _webSocket = newIF->QueryInterface<IWebSocket>();
                    _textSocket = newIF->QueryInterface<ITextSocket>();
                    _rawSocket = newIF->QueryInterface<IChannel>();
                    _webSecurity = newIF->QueryInterface<ISecurity>();
                    _jsonrpc = newIF->QueryInterface<IDispatcher>();

                    _composit.AcquireInterfaces(newIF);
                    if (_webSecurity == nullptr) {
                        _webSecurity = _administrator.Configuration().Security();
                        _webSecurity->AddRef();
                    }

                    _pluginHandling.Lock();
                    _handler = newIF;

                    uint32_t events = _administrator.SubSystemInfo().Value();

                    _precondition.Evaluate(events);
                    _termination.Evaluate(events);

                    _external.SetInterface(newIF);

                    _pluginHandling.Unlock();
                }
            }
            void ReleaseInterfaces()
            {
                _pluginHandling.Lock();

                ASSERT(State() != ACTIVATED);

                IPlugin* currentIF = _handler;

                if (_webRequest != nullptr) {
                    _webRequest->Release();
                    _webRequest = nullptr;
                }
                if (_webSocket != nullptr) {
                    _webSocket->Release();
                    _webSocket = nullptr;
                }
                if (_textSocket != nullptr) {
                    _textSocket->Release();
                    _textSocket = nullptr;
                }
                if (_rawSocket != nullptr) {
                    _rawSocket->Release();
                    _rawSocket = nullptr;
                }
                if (_webSecurity != nullptr) {
                    _webSecurity->Release();
                    _webSecurity = nullptr;
                }
                if (_extended != nullptr) {
                    _extended->Release();
                    _extended = nullptr;
                }
                if (_jsonrpc != nullptr) {
                    _jsonrpc->Release();
                    _jsonrpc = nullptr;
                }

                _composit.ReleaseInterfaces();
                if (_connection != nullptr) {
                    // Lets record the ID associated with this connection.
                    // If the other end of this connection (indicated by the
                    // ID) is not destructed the next time we start this plugin
                    // again, we will forcefully kill it !!!
                    _lastId = _connection->Id();
                    _connection->Terminate();
                    _connection->Release();
                    _connection = nullptr;
                }

                _handler = nullptr;

                _pluginHandling.Unlock();

                if (currentIF != nullptr) {
                    _external.SetInterface(nullptr);
                    currentIF->Release();
                }

                if (_library.IsLoaded() == true) {
                    Core::ServiceAdministrator::Instance().ReleaseLibrary(std::move(_library));
                }
            }

        protected:
            ServiceMap& Administrator() {
                return (_administrator);
            }
            const ServiceMap& Administrator() const
            {
                return (_administrator);
            }


        private:
            mutable Core::CriticalSection _pluginHandling;
            mutable Core::CriticalSection _queryInterfaceLock; // a little shortcut to protect both the QueryInterface from Plugin deinitializing which could make the QueryInterface to the OOP part of a plugin crash (and to facilitate sending the Plugin Deactivated notifications while still allow QueryInterface to be called)
                                                             // the whole plugin state handling including locking needs a redesign...

            // The handlers that implement the actual logic behind the service
            IPlugin* _handler;
            IPluginExtended* _extended;
            IWeb* _webRequest;
            IWebSocket* _webSocket;
            ITextSocket* _textSocket;
            IChannel* _rawSocket;
            ISecurity* _webSecurity;
            IDispatcher* _jsonrpc;
            IStateControl* _stateControl;
            reason _reason;
            Condition _precondition;
            Condition _termination;
            uint32_t _activity;
            RPC::IRemoteConnection* _connection;
            uint32_t _lastId;
            ControlData _metadata;
            Core::Library _library;
#ifdef HIBERNATE_SUPPORT_ENABLED
            void* _hibernateStorage;
#endif
            ExternalAccess _external;
            ServiceMap& _administrator;
            Core::SinkType<Composit> _composit;
            Jobs _jobs;
            mode _type;

            static Core::ProxyType<Web::Response> _unavailableHandler;
            static Core::ProxyType<Web::Response> _missingHandler;
        };


        class ThunderExtensionService : public Service {
        public:
            ThunderExtensionService() = delete;
            ThunderExtensionService(ThunderExtensionService&&) = delete;
            ThunderExtensionService(const ThunderExtensionService&) = delete;
            ThunderExtensionService& operator=(ThunderExtensionService&&) = delete;
            ThunderExtensionService& operator=(const ThunderExtensionService&) = delete;

            ThunderExtensionService(const PluginHost::Config& server, const Plugin::Config& plugin, ServiceMap& administrator, const mode type, const Core::ProxyType<RPC::InvokeServer>& handler)
                : Service(server, plugin, administrator, type, handler)
            {
            }

            ~ThunderExtensionService() override = default;

        public:

            RPC::IStringIterator* GetLibrarySearchPaths(const string& locator) const override
            {
                // Without an explicit allow-list, search the extension roots before the normal service roots.
                // Configured linker plugin paths override all implicit roots, including extension roots.

                std::vector<string> searchPaths;

                if (Administrator().Configuration().LinkerPluginPaths().empty() == true) {
                    const std::vector<string> extensionPaths{ ExtensionPath(), Administrator().Configuration().AppPath() + _T("Extensions/") };
                    searchPaths = PluginHost::Service::BuildLibrarySearchPaths(PluginHost::Service::Configuration().SystemRootPath, locator, extensionPaths);
                }

                RPC::IStringIterator* paths = Service::GetLibrarySearchPaths(locator);

                ASSERT(paths != nullptr);

                string path;
                while (paths->Next(path) == true) {
                    searchPaths.push_back(path);
                };

                paths->Release();
                paths = nullptr;

                return (Core::ServiceType<RPC::StringIterator>::Create<RPC::IStringIterator>(searchPaths));
            }

            string ExtensionPath() const override
            {
                return (Administrator().Configuration().ExtensionPath());
            }

            bool Cloneable() const override
            {
                return false;
            }

            bool AllowedHibernate() const override
            {
                return false;
            }

            bool AllowedUnavailable() const override
            {
                return false;
            }

            bool PriorityStart() const override
            {
                return true;
            }

            bool AutoActivationAlwaysEnabled() const override
            {
                return true;
            }

        private:
            bool AllowedLocal() const override
            {
                return true;
            }
            bool AllowedDistributed() const override
            {
                return false;
            }
            bool AllowedContainer() const override
            {
                return false;
            }
        };

        class Override : public Core::JSON::Container {
        private:
            class Plugin : public Core::JSON::Container {
            public:
                Plugin& operator=(Plugin const& other) = delete;

                Plugin()
                    : Core::JSON::Container()
                    #ifndef __DISABLE_USE_COMPLEMENTARY_CODE_SET__
                    , Configuration()
                #else
                    , Configuration(_T("{}"), false)
                #endif
                    , SystemRootPath()
                    , StartMode()
                    , Resumed()
                {
                    Add(_T("configuration"), &Configuration);
                    Add(_T("systemrootpath"), &SystemRootPath);
                    Add(_T("startmode"), &StartMode);
                    Add(_T("resumed"), &Resumed);
                }
                Plugin(const string& config, const string& systemRootPath, const PluginHost::IShell::startmode value, const bool resumed)
                    : Core::JSON::Container()
#ifndef __DISABLE_USE_COMPLEMENTARY_CODE_SET__
                    , Configuration(config)
#else
                    , Configuration(config, false)
#endif
                    , SystemRootPath(systemRootPath)
                    , StartMode(static_cast<Thunder::Plugin::Configuration::startmode>(value))
                    , Resumed(resumed)
                {
                    Add(_T("configuration"), &Configuration);
                    Add(_T("systemrootpath"), &SystemRootPath);
                    Add(_T("startmode"), &StartMode);
                    Add(_T("resumed"), &Resumed);
                }
                Plugin(Plugin const& copy)
                    : Core::JSON::Container()
                    , Configuration(copy.Configuration)
                    , SystemRootPath(copy.SystemRootPath)
                    , StartMode(copy.StartMode)
                    , Resumed(copy.Resumed)
                {
                    Add(_T("configuration"), &Configuration);
                    Add(_T("systemrootpath"), &SystemRootPath);
                    Add(_T("startmode"), &StartMode);
                    Add(_T("resumed"), &Resumed);
                }
                Plugin(Plugin&& move)
                    : Core::JSON::Container()
                    , Configuration(std::move(move.Configuration))
                    , SystemRootPath(std::move(move.SystemRootPath))
                    , StartMode(std::move(move.StartMode))
                    , Resumed(std::move(move.Resumed))
                {
                    Add(_T("configuration"), &Configuration);
                    Add(_T("systemrootpath"), &SystemRootPath);
                    Add(_T("startmode"), &StartMode);
                    Add(_T("resumed"), &Resumed);
                }

                ~Plugin() override = default;

            public:
#ifndef __DISABLE_USE_COMPLEMENTARY_CODE_SET__
                Core::JSON::Variant Configuration;
#else
                Core::JSON::String Configuration;
#endif
                Core::JSON::String SystemRootPath;
                Core::JSON::EnumType<Thunder::Plugin::Configuration::startmode> StartMode;
                Core::JSON::Boolean Resumed;
            };

            using Callsigns = std::unordered_map<string, Plugin>;

        private:
            static const TCHAR* PluginHostCallsign() {return _T("PluginHost");}

        public:
            Override(const Override&) = delete;
            Override& operator=(const Override&) = delete;

            Override(PluginHost::Config& serverconfig, ServiceMap& services, const string& persistentFolder)
                : Services()
                , Prefix(serverconfig.Prefix())
                , IdleTime(serverconfig.IdleTime())
                , _services(services)
                , _serverconfig(serverconfig)
                , _persistentFolder(persistentFolder)
                , _callsigns()
            {
                Add(_T("Services"), &Services);
                Add(_T("prefix"), &Prefix);
                Add(_T("idletime"), &IdleTime);
            }
            ~Override() = default;

        public:
            uint32_t LoadPluginHost()
            {
                return (LoadPluginHostConfig());
            }

            uint32_t Load()
            {
                uint32_t result = Core::ERROR_NONE;

                ServiceMap::Iterator indexService(_services.Services());
                while (indexService.Next() == true) {
                    const string& currentCallsign = indexService->Callsign();

                    auto indexCallsigns = RegisterService(currentCallsign);
                    ASSERT(indexCallsigns != _callsigns.end());

                    Core::File storage(CreateOverridePath(currentCallsign));
                    if (storage.Exists() == true) {
                        if (storage.Open(true) == true) {

                            indexCallsigns->second.Clear();
                            indexCallsigns->second.IElement::FromFile(storage);

                            if (indexCallsigns->second.IsSet() == true) {
                                if (indexCallsigns->second.Configuration.IsSet() == true) {
                                    indexService->ConfigLine(indexCallsigns->second.Configuration.Value());
                                }
                                if (indexCallsigns->second.SystemRootPath.IsSet() == true) {
                                    indexService->SystemRootPath(indexCallsigns->second.SystemRootPath.Value());
                                }
                                if (indexCallsigns->second.StartMode.IsSet() == true) {
                                    indexService->StartMode(static_cast<PluginHost::IShell::startmode>(indexCallsigns->second.StartMode.Value()));
                                }
                                if (indexCallsigns->second.Resumed.IsSet() == true) {
                                    indexService->Resumed(indexCallsigns->second.Resumed.Value());
                                }
                            }
                            storage.Close();
                        }
                        else if (result == Core::ERROR_NONE) {
                            result = storage.ErrorCode();
                        }
                    }
                }
                return result;
            }

            uint32_t Save(const Core::OptionalType<string>& callsign)
            {
                uint32_t result = Core::ERROR_NONE;

                const bool saveAll = (callsign.IsSet() == false);
                const bool isPluginHost = (callsign.IsSet() == true) && (callsign.Value() == PluginHostCallsign());
                if (isPluginHost == true) {
                    const uint32_t rc = SavePluginHostConfig();
                    if ((result == Core::ERROR_NONE) && (rc != Core::ERROR_NONE)) {
                        result = rc;
                    }
                }

                if (saveAll == true) {
                    ServiceMap::Iterator index(_services.Services());
                    while (index.Next() == true) {
                        const uint32_t rc = PersistOverride(*index.Current());
                        if ((result == Core::ERROR_NONE) && (rc != Core::ERROR_NONE)) {
                            result = rc;
                        }
                    }
                }
                else if (isPluginHost == false) {
                    bool found = false;

                    const string& raw = callsign.Value();
                    const string target = (raw.empty() == true) ? _services.ControllerCallsign() : raw;
                    ServiceMap::Iterator index(_services.Services());
                    while (index.Next() == true) {
                        if (index->Callsign() == target) {
                            const uint32_t rc = PersistOverride(*index.Current());
                            if ((result == Core::ERROR_NONE) && (rc != Core::ERROR_NONE)) {
                                result = rc;
                            }
                            found = true;
                            break;
                        }
                    }

                    if (found == false) {
                        result = Core::ERROR_GENERAL;
                    }
                }
                return result;
            }

            uint32_t Destroy(const Core::OptionalType<string>& callsign)
            {
                uint32_t result = Core::ERROR_NONE;

                const bool destroyAll = (callsign.IsSet() == false);
                const bool isPluginHost = (callsign.IsSet() == true) && (callsign.Value() == PluginHostCallsign());

                if (isPluginHost == true) {
                    const uint32_t rc = DestroyOverride(PluginHostCallsign());
                    if ((result == Core::ERROR_NONE) && (rc != Core::ERROR_NONE)) {
                        result = rc;
                    }
                }

                if (destroyAll == true) {
                    ServiceMap::Iterator index(_services.Services());
                    while (index.Next() == true) {
                        const uint32_t rc = DestroyOverride(index->Callsign());
                        if ((result == Core::ERROR_NONE) && (rc != Core::ERROR_NONE)) {
                            result = rc;
                        }
                    }
                }
                else if (isPluginHost == false) {
                    bool found = false;

                    const string& raw = callsign.Value();
                    const string target = (raw.empty() == true) ? _services.ControllerCallsign() : raw;
                    ServiceMap::Iterator index(_services.Services());
                    while (index.Next() == true) {
                        if (index->Callsign() == target) {
                            const uint32_t rc = DestroyOverride(target);
                            if ((result == Core::ERROR_NONE) && (rc != Core::ERROR_NONE)) {
                                result = rc;
                            }
                            found = true;
                            break;
                        }
                    }
                    if (found == false) {
                        result = Core::ERROR_GENERAL;
                    }
                }
                return result;
            }

            Core::JSON::Container Services;
            Core::JSON::String Prefix;
            Core::JSON::DecUInt16 IdleTime;

        private:
            uint32_t PersistOverride(PluginHost::IShell& shell)
            {
                uint32_t result = Core::ERROR_NONE;

                const string config = shell.ConfigLine();
                const string& callsign = shell.Callsign();
                const Thunder::Plugin::Config* readOnlyConfig = _serverconfig.Plugin(callsign);
                
                if (readOnlyConfig == nullptr) {
                    return result;
                }

#ifndef __DISABLE_USE_COMPLEMENTARY_CODE_SET__
                auto ParseAndUnwrap = [](const string& json, Core::JSON::Variant& out) -> bool {
                    Core::OptionalType<Core::JSON::Error> err;
                    Core::JSON::Variant root;
                    root.FromString(json, err);

                    if (err.IsSet() == true) {
                        return false;
                    }

                    // configuration is wrapped as {"configuration": X}, so need to unwrap the X part
                    if (root.Content() == Core::JSON::Variant::type::OBJECT) {
                        const Core::JSON::VariantContainer obj = root.Object();
                        const Core::JSON::Variant* inner = obj.FindValue(_T("configuration"));
                        if (inner != nullptr) {
                            out = *inner;
                            return true;
                        }
                    }
                    out = std::move(root);
                    return (out.IsValid() == true);
                };

                auto PersistToFile = [&](const Core::JSON::Variant& configValue) -> uint32_t {
#else
                auto PersistToFile = [&](const string& configValue) -> uint32_t {
#endif
                    uint32_t rc = Core::ERROR_NONE;

                    Core::File storage(CreateOverridePath(callsign));
                    if (storage.Create() == true) {

                        Callsigns::iterator it = RegisterService(callsign);
                        ASSERT(it != _callsigns.end());

                        it->second.Configuration = configValue;
                        it->second.SystemRootPath = shell.SystemRootPath();
                        it->second.StartMode = static_cast<Thunder::Plugin::Configuration::startmode>(shell.StartMode());
                        it->second.Resumed = shell.Resumed();

                        it->second.IElement::ToFile(storage);
                        storage.Close();
                    }
                    else {
                        rc = storage.ErrorCode();
                    }
                    return rc;
                };

#ifndef __DISABLE_USE_COMPLEMENTARY_CODE_SET__
                Core::JSON::Variant runtimeVariant;
                Core::JSON::Variant defaultVariant;

                const bool runtimeIsJson = ParseAndUnwrap(config, runtimeVariant);

                if (runtimeIsJson == false) {
                    if (config != readOnlyConfig->Configuration.Value()) {
                        result = PersistToFile(config);
                    }
                    else {
                        result = DestroyOverride(callsign);
                    }
                }
                else {
                    const bool defaultIsJson = ParseAndUnwrap(readOnlyConfig->Configuration.Value(), defaultVariant);

                    bool differs = true;
                    if (defaultIsJson == false) {
                        differs = (config != readOnlyConfig->Configuration.Value());
                    }
                    else if ((runtimeVariant.Content() == Core::JSON::Variant::type::OBJECT) &&
                            (defaultVariant.Content() == Core::JSON::Variant::type::OBJECT)) {
                        differs = !(runtimeVariant.Object() == defaultVariant.Object());
                    }
                    else {
                        differs = (runtimeVariant.Value() != defaultVariant.Value());
                    }

                    if (differs == true) {
                        result = PersistToFile(runtimeVariant);
                    }
                    else {
                        result = DestroyOverride(callsign);
                    }
                }
#else
                if (config != readOnlyConfig->Configuration.Value()) {
                    result = PersistToFile(config);
                }
                else {
                    result = DestroyOverride(callsign);
                }
#endif
                return result;
            }

            uint32_t DestroyOverride(const string& target) const
            {
                uint32_t result = Core::ERROR_NONE;
                Core::File storage(CreateOverridePath(target));
                if (storage.Exists() == true) {
                    if (storage.Destroy() == false) {
                        result = storage.ErrorCode();
                    }
                }
                return result;
            }

            uint32_t LoadPluginHostConfig()
            {
                uint32_t result = Core::ERROR_NONE;

                Core::File storage(CreateOverridePath(PluginHostCallsign()));
                if (storage.Exists() == true) {
                    if (storage.Open(true) == true) {
                        IElement::FromFile(storage);
                        Config::Attributes attributes(_serverconfig.ActiveAttributes());

                        if (Prefix.IsSet() == true) {
                            attributes.Prefix = Prefix.Value();
                        }
                        if (IdleTime.IsSet() == true) {
                            attributes.IdleTime = IdleTime.Value();
                        }
                        _serverconfig.LoadAttributes(attributes);

                        storage.Close();
                    }
                    else {
                        result = storage.ErrorCode();
                    }
                }
                return result;
            }

            uint32_t SavePluginHostConfig()
            {
                uint32_t result = Core::ERROR_NONE;
                const Config::Attributes pending(_serverconfig.PendingAttributes());
                Core::File storage(CreateOverridePath(PluginHostCallsign()));

                if (storage.Create() == true) {
                    Prefix = pending.Prefix;
                    IdleTime = pending.IdleTime;

                    if (IElement::ToFile(storage) == false) {
                        result = storage.ErrorCode();
                        if (result == Core::ERROR_NONE) {
                            result = Core::ERROR_WRITE_ERROR;
                        }
                    }
                    storage.Close();

                    if (result != Core::ERROR_NONE) {
                        storage.Destroy();
                    }
                }
                else {
                    result = storage.ErrorCode();
                }
                return result;
            }

            string CreateOverridePath(const string& callsign) const {
                string outPath;
                outPath.reserve(_persistentFolder.size() + callsign.size() + 5); // 5 = strlen of .json
                outPath.append(_persistentFolder).append(callsign).append(".json");
                return outPath;
            }

            Callsigns::iterator RegisterService(const std::string& name) {
                auto it = _callsigns.find(name);
                if (it == _callsigns.end()) {
                    auto res = _callsigns.emplace(
                        std::piecewise_construct,
                        std::make_tuple(name),
                        std::make_tuple(_T("{}"), "", PluginHost::IShell::startmode::UNAVAILABLE, false));
                    it = res.first;
        
                    if (res.second) {
                        Services.Add(it->first.c_str(), &it->second);
                    }
                }
                return it;
            }

            ServiceMap& _services;
            PluginHost::Config& _serverconfig;
            const string _persistentFolder;
            Callsigns _callsigns;
        };

        class ServiceMap {
        public:
            class Iterator {
            public:
                Iterator()
                    : _container()
                    , _index()
                    , _position(0) {
                }
                Iterator(Shells&& services)
                    : _container(std::move(services))
                    , _index()
                    , _position(0) {
                }
                Iterator(Iterator&& move)
                    : _container(std::move(move._container))
                    , _index()
                    , _position(0) {
                }
                Iterator(const Iterator& copy)
                    : _container(copy._container)
                    , _index()
                    , _position(0) {
                }
                ~Iterator() {
                    for (const std::pair<const string, PluginHost::IShell*>& entry :  _container) {
                        entry.second->Release();
                    }
                }

                Iterator& operator=(Iterator&& move) {
                    if (this != &move) {
                        _container = std::move(move._container);
                        _index = std::move(move._index);
                        _position = move._position;
                    }
                    return (*this);
                }
                Iterator& operator=(const Iterator& copy) {
                    _container = copy._container;
                    _position = copy._position;
                    if (_position > 0) {
                        _index = _container.begin();
                        uint32_t steps = _position - 1;
                        while ((steps != 0) && (_index != _container.end())) {
                            _index++;
                            steps--;
                        }
                    }
                    return (*this);
                }

            public:
                bool IsValid() const {
                    return ((_position > 0) && (_index != _container.end()));
                }
                void Reset() {
                    _position = 0;
                }
                bool Next() {
                    if (_position == 0) {
                        _position = 1;
                        _index = _container.begin();
                    }
                    else if (_index != _container.end()) {
                        _position++;
                        _index++;
                    }
                    return (_index != _container.end());
                }
                const string& Index() const {
                    ASSERT(IsValid());
                    return (_index->first);
                }
                Core::ProxyType<PluginHost::IShell> Current() {
                    ASSERT(IsValid());
                    return (Core::ProxyType<PluginHost::IShell>(static_cast<Core::IReferenceCounted&>(*_index->second), *_index->second));
                }
                uint32_t Count() const {
                    return (static_cast<uint32_t>(_container.size()));
                }
                Core::ProxyType<PluginHost::IShell> operator->() {
                    ASSERT(IsValid());
                    return (Core::ProxyType<PluginHost::IShell>(static_cast<Core::IReferenceCounted&>(*_index->second), *_index->second));
                }
                Core::ProxyType<const PluginHost::IShell> operator->() const {
                    ASSERT(IsValid());
                    return (Core::ProxyType<const PluginHost::IShell>(static_cast<Core::IReferenceCounted&>(*_index->second), *_index->second));
                }

            private:
                 Shells _container;
                 Shells::iterator _index;
                 uint32_t _position;
            }; 

        private:
            class Notifier {
            private:
                class AllNotifier {
                public:
                    AllNotifier() = default;
                    ~AllNotifier() = default;

                    bool SendNotification(const string&, PluginHost::IShell*) const
                    {
                        return true;
                    }

                    template <typename... Args>
                    bool ConsideredDuplicate(Args&&...) const
                    {
                        return true;
                    }

                    bool operator==(const AllNotifier&) const
                    {
                        return true;
                    }

                    bool operator!=(const AllNotifier& other) const
                    {
                        return !(*this == other);
                    }

                };
                class CallsignNotifier {
                public:
                    CallsignNotifier(const string& callsign)
                        : _callsign(callsign) 
                    {
                        ASSERT(callsign.empty() == false);
                    }
                    CallsignNotifier(string&& callsign)
                        : _callsign(std::move(callsign))
                    {
                    }
                    ~CallsignNotifier() = default;

                    bool SendNotification(const string& callsign, PluginHost::IShell*) const
                    {
                        return (_callsign == callsign);
                    }

                    bool ConsideredDuplicate() const
                    {
                        return true;
                    }

                    bool ConsideredDuplicate(const string& callsign) const
                    {
                        return (_callsign == callsign);
                    }

                    bool ConsideredDuplicate(const uint32_t) const
                    {
                        return true;
                    }

                    bool operator==(const CallsignNotifier& other) const
                    {
                        return _callsign == other._callsign;
                    }

                    bool operator!=(const CallsignNotifier& other) const
                    {
                        return !(*this == other);
                    }

                private:
                    string _callsign;
                };
                class InterfaceNotifier {
                public:
                    InterfaceNotifier(const uint32_t interface_id)
                        : _interface_id(interface_id)
                    {
                    }
                    ~InterfaceNotifier() = default;

                    bool SendNotification(const string&, PluginHost::IShell* shell) const
                    {
                        ASSERT(shell != nullptr);

                        return shell->IsInterfaceSupported(_interface_id);
                    }

                    bool ConsideredDuplicate() const
                    {
                        return true;
                    }
                    bool ConsideredDuplicate(const string&) const
                    {
                        return true;
                    }
                    bool ConsideredDuplicate(const uint32_t interface_id) const
                    {
                        return (_interface_id == interface_id);
                    }

                    bool operator==(const InterfaceNotifier& other) const
                    {
                        return _interface_id == other._interface_id;
                    }

                    bool operator!=(const InterfaceNotifier& other) const
                    {
                        return !(*this == other);
                    }

                private:
                    uint32_t _interface_id;
                };

            public:
                Notifier()
                    : _type(Type::ALL)
                    , _allnotifier()
                {
                }
                Notifier(const string& callsign) 
                    : _type(Type::CALLSIGN)
                    , _callsignnotifier(callsign)
                {
                }
                Notifier(string&& callsign)
                    : _type(Type::CALLSIGN)
                    , _callsignnotifier(std::move(callsign))
                {
                }
                Notifier(const uint32_t interface_id)
                    : _type(Type::INTERFACE)
                    , _interfacenotifier(interface_id)
                {
                }
                ~Notifier()
                {
                    switch (_type) 
                    {
                        case Type::ALL:
                            _allnotifier.~AllNotifier();
                            break;
                        case Type::CALLSIGN:
                            _callsignnotifier.~CallsignNotifier();
                            break;
                        case Type::INTERFACE:
                            _interfacenotifier.~InterfaceNotifier();
                            break;
                        default:
                            ASSERT(false);
                        }
                }

                Notifier(Notifier&& other) 
                    : _type(other._type)
                {
                    switch (_type) {
                    case Type::ALL:
                        _allnotifier = std::move(other._allnotifier);
                        break;
                    case Type::CALLSIGN:
                        _callsignnotifier = std::move(other._callsignnotifier);
                        break;
                    case Type::INTERFACE:
                        _interfacenotifier = std::move(other._interfacenotifier);
                        break;
                    default:
                        ASSERT(false);
                    }
                }
                Notifier& operator=(Notifier&& other) 
                {
                    if (this != &other) {
                        _type = other._type;
                        switch (_type) {
                        case Type::ALL:
                            _allnotifier = std::move(other._allnotifier);
                            break;
                        case Type::CALLSIGN:
                            _callsignnotifier = std::move(other._callsignnotifier);
                            break;
                        case Type::INTERFACE:
                            _interfacenotifier = std::move(other._interfacenotifier);
                            break;
                        default:
                            ASSERT(false);
                        }
                    }
                    return *this;
                }
                Notifier(const Notifier&) = delete;
                Notifier& operator=(const Notifier&) = delete;

            public:
                bool SendNotification(const string& callsign, PluginHost::IShell* entry) const
                {
                    bool send = false;
                    switch (_type) {
                    case Type::ALL:
                        send = _allnotifier.SendNotification(callsign, entry);
                        break;
                    case Type::CALLSIGN:
                        send = _callsignnotifier.SendNotification(callsign, entry);
                        break;
                    case Type::INTERFACE:
                        send = _interfacenotifier.SendNotification(callsign, entry);
                        break;
                    default:
                        ASSERT(false);
                    }
                    return send;
                }

                // checks duplicate for new callsign notifier
                template <typename... Args>
                bool ConsideredDuplicate(const Args&... args) const
                {
                    bool duplicate = true;
                    switch (_type) {
                    case Type::ALL:
                        duplicate = _allnotifier.ConsideredDuplicate(args...);
                        break;
                    case Type::CALLSIGN:
                        duplicate = _callsignnotifier.ConsideredDuplicate(args...);
                        break;
                    case Type::INTERFACE:
                        duplicate = _interfacenotifier.ConsideredDuplicate(args...);
                        break;
                    default:
                        ASSERT(false);
                    }
                    return duplicate;
                }

                bool IsEqual() const
                {
                    bool same = true;
                    switch (_type) {
                    case Type::ALL:
                        same = true;
                        break;
                    case Type::CALLSIGN:
                    case Type::INTERFACE:
                        same = false;
                        break;
                    default:
                        ASSERT(false);
                    }
                    return same;
                }

                bool IsEqual(const string& callsign) const
                {
                    bool same = true;
                    switch (_type) {
                    case Type::ALL:
                    case Type::INTERFACE:
                        same = false;
                        break;
                    case Type::CALLSIGN:
                        same = (_callsignnotifier == CallsignNotifier(callsign));
                        break;
                    default:
                        ASSERT(false);
                    }
                    return same;
                }

                bool IsEqual(const uint32_t interface_id) const
                {
                    bool same = true;
                    switch (_type) {
                    case Type::ALL:
                    case Type::CALLSIGN:
                        same = false;
                        break;
                    case Type::INTERFACE:
                        same = (_interfacenotifier == InterfaceNotifier(interface_id));
                        break;
                    default:
                        ASSERT(false);
                    }
                    return same;
                }


            private:
                enum class Type : uint8_t { ALL, CALLSIGN, INTERFACE };

                Type _type;

                union {
                    AllNotifier _allnotifier;
                    CallsignNotifier _callsignnotifier;
                    InterfaceNotifier _interfacenotifier;
                };
            };

            template <typename NOTIFICATION>
            class Notifiers
            {
            public:
                Notifiers()
                    : _notifiers()
                    , _notificationLock()
                {
                }
                ~Notifiers() = default;

                Notifiers(Notifiers&&) = delete;
                Notifiers(const Notifiers&) = delete;
                Notifiers& operator=(Notifiers&&) = delete;
                Notifiers& operator=(const Notifiers&) = delete;

                uint32_t Size() const
                {
                    _notificationLock.Lock();
                    uint32_t size = static_cast<uint32_t>(_notifiers.size());
                    _notificationLock.Unlock();
                    return size;
                }

                //return true when added 
                template <typename... Args>
                bool Add(NOTIFICATION* notification, Args&&... args)
                {
                    _notificationLock.Lock();

                    bool allowed = RegistrationAllowed(notification, args...);

                    ASSERT(allowed == true);

                    if (allowed == true) {
                        notification->AddRef();
                        _notifiers.emplace(std::piecewise_construct,
                            std::forward_as_tuple(notification),
                            std::forward_as_tuple(std::forward<Args>(args)...));
                    }

                    _notificationLock.Unlock();

                    return allowed;
                }

                // return true when removed
                template <typename... Args>
                bool Remove(const NOTIFICATION* const notification, Args&&... args)
                {
                    bool found = false;

                    _notificationLock.Lock();

                    auto range = _notifiers.equal_range(const_cast<NOTIFICATION*>(notification));
                    for (auto it = range.first; it != range.second; ++it) {
                        if (it->second.IsEqual(std::forward<Args>(args)...) == true) {
                            NOTIFICATION* foundnotification = it->first;
                            _notifiers.erase(it);
                            foundnotification->Release();
                            foundnotification = nullptr;
                            found = true;
                            break; // there can only be one equal..
                        }
                    }
                    _notificationLock.Unlock();

                    return found;
                }
                void RemoveAll(const NOTIFICATION* const notification)
                {
                    _notificationLock.Lock();

                    auto range = _notifiers.equal_range(const_cast<NOTIFICATION*>(notification));
                    auto it = range.first;
                    while (it != range.second) {
                        NOTIFICATION* foundnotification = it->first;
                        it = _notifiers.erase(it);
                        foundnotification->Release();
                        foundnotification = nullptr;
                    }

                    _notificationLock.Unlock();
                }
                void RemoveAll(const Core::IUnknown* const notification)
                {
                    _notificationLock.Lock();

                    auto it = _notifiers.begin();
                    while (it != _notifiers.end()) {
                        if (static_cast<const Core::IUnknown*>(it->first) == notification) {
                            NOTIFICATION* foundnotification = it->first;
                            it = _notifiers.erase(it);
                            foundnotification->Release();
                            foundnotification = nullptr;
                        } else {
                            ++it;
                        }
                    }

                    _notificationLock.Unlock();
                }
                void Notify(const string& callsign, PluginHost::IShell* entry, Core::hresult (NOTIFICATION::*notificatonmethod)(const string& callsign, IShell* plugin))
                {
                    _notificationLock.Lock();

                    auto it = _notifiers.begin();
                    while (it != _notifiers.end()) {
                        if (it->second.SendNotification(callsign, entry) == true) {
                            Core::hresult result = (it->first->*notificatonmethod)(callsign, entry);
                            if (result == Core::ERROR_CANCEL) {
                                NOTIFICATION* foundnotification = it->first;
                                it = _notifiers.erase(it);
                                foundnotification->Release();
                                foundnotification = nullptr;
                            } else {
                                ++it;
                            }
                        } else {
                            ++it;
                        }
                    }

                    _notificationLock.Unlock();
                }

                void Notify(const string& callsign, PluginHost::IShell* entry, void (PluginHost::IPlugin::ILifeTime::*notificatonmethod)(const string& callsign, IShell* plugin)) const
                {
                    _notificationLock.Lock();

                    for (const auto& notifier : _notifiers) {
                        if (notifier.second.SendNotification(callsign, entry) == true) {
                            PluginHost::IPlugin::ILifeTime* lifeTime = notifier.first->template QueryInterface<PluginHost::IPlugin::ILifeTime>();
                            if (lifeTime != nullptr) {
                                (lifeTime->*notificatonmethod)(callsign, entry);
                                lifeTime->Release();
                            }
                        }
                    }

                    _notificationLock.Unlock();
                }

                template<typename FUNCTION>
                void Visit(FUNCTION function) const
                {
                    _notificationLock.Lock();

                    for (const auto& notifier : _notifiers) {
                        function(notifier.first);
                    }

                    _notificationLock.Unlock();
                }

            private:
                template <typename... Args>
                bool RegistrationAllowed(NOTIFICATION* notification, const Args&... args) const
                {
                    bool notallowed = false; 
                    auto range = _notifiers.equal_range(notification);
                    for (auto it = range.first; it != range.second; ++it) {
                        notallowed = it->second.ConsideredDuplicate(args...);
                        if (notallowed == true) {
                            break;
                        }
                    }
                    return (notallowed == false);
                }

            private:
                std::unordered_multimap<NOTIFICATION*, Notifier> _notifiers;
                mutable Core::CriticalSection _notificationLock;
            };

            using Plugins = std::unordered_map<string, Core::ProxyType<Service>>;
            using RemoteInstantiators = std::unordered_map<string, IRemoteInstantiation*>;
            using ShellNotifiers = std::vector<Exchange::Controller::IShells::INotification*>;
            using ChannelObservers = std::vector<IShell::IConnectionServer::INotification*>;

            // returns false if wants to be unregistered again (quite unexpected) 
            bool Snapshot(PluginHost::IPlugin::INotification* sink, const Core::OptionalType<string>& callsign)
            {
                bool keepregistered = true;

                ASSERT(sink != nullptr);

                if (callsign.IsSet() == true) {
                    Core::ProxyType<IShell> shell;

                    if (FromIdentifier(callsign.Value(), shell) == Core::ERROR_NONE) {

                        if (shell->State() == IShell::ACTIVATED) {
                            if (sink->CancelableActivated(shell->Callsign(), shell.operator->()) == Core::ERROR_CANCEL) {
                                keepregistered = false;
                            }
                        }
                    }
                }
                else {
                    _adminLock.Lock();

                    for (auto& index : _services) {
                        ASSERT(index.second.IsValid());

                        Core::ProxyType<Service> service(index.second);

                        ASSERT(service.IsValid());

                        if ((service.IsValid() == true) && (service->State() == IShell::ACTIVATED)) {
                            if( sink->CancelableActivated(service->Callsign(), service.operator->()) == Core::ERROR_CANCEL) {
                                keepregistered = false;
                                break;
                            }   

                            // Report any composite plugins that are active..
                            service->Composits().Visit([&](const string& callsign, IShell* proxy) {
                                if (proxy->State() == IShell::ACTIVATED) {
                                    if ((keepregistered == true) && (sink->CancelableActivated(callsign, proxy) == Core::ERROR_CANCEL)) {
                                        keepregistered = false;
                                    }   
                                }
                            });

                            if (keepregistered == false) {
                                break;
                            }
                        }
                    }
                    _adminLock.Unlock();
                }
                return keepregistered;  
            }

            // returns false if wants to be unregistered again (quite unexpected) 
            bool Snapshot(PluginHost::IPlugin::INotification* sink, const uint32_t interface_id)
            {
                ASSERT(sink != nullptr);

                bool keepregistered = true;

                _adminLock.Lock();

                for (auto& index : _services) {
                    ASSERT(index.second.IsValid());

                    Core::ProxyType<Service> service(index.second);

                    ASSERT(service.IsValid());

                    if ((service.IsValid() == true) && (service->State() == IShell::ACTIVATED)) {

                        if (service.operator->()->IsInterfaceSupported(interface_id) == true) {
                            if (sink->CancelableActivated(service->Callsign(), service.operator->()) == Core::ERROR_CANCEL) {
                                keepregistered = false;
                                break;
                            }
                        }

                        // Report any composite plugins that are active..
                        service->Composits().Visit([&](const string& callsign, IShell* proxy) {
                            if ((keepregistered == true) && (proxy->State() == IShell::ACTIVATED)) {

                                if (proxy->IsInterfaceSupported(interface_id) == true) {
                                    if (sink->CancelableActivated(callsign, proxy) == Core::ERROR_CANCEL) {
                                        keepregistered = false;
                                    }
                                }
                            }
                        });

                        if (keepregistered == false) {
                            break;
                        }   
                    }
                }
                _adminLock.Unlock();

                return keepregistered;
            }

            class CommunicatorServer : public RPC::Communicator {
            private:
                using Observers = std::vector<IShell::ICOMLink::INotification*>;
                using Danglings = RPC::Communicator::Danglings;

                class DistributedServer {
                private:
                    // This class keeps track of a plugin instantiated on a different Host. It is a connection that  
                    // will not pass Messaging information to this instance of Thunder. The plugin will connect to
                    // This instance directly.
                    class RemoteLink : public RPC::Communicator::RemoteConnection {
                    public:
                        RemoteLink() = delete;
                        RemoteLink(RemoteLink&&) = delete;
                        RemoteLink(const RemoteLink&) = delete;
                        RemoteLink& operator=(RemoteLink&&) = delete;
                        RemoteLink& operator=(const RemoteLink&) = delete;

                        RemoteLink(DistributedServer& parent, const RPC::Object& instance)
                            : RemoteConnection()
                            , _parent(parent)
                            , _object(instance) {
                        }
                        ~RemoteLink() override = default;

                    public:
                        uint32_t Launch() override
                        {
                            return (_parent.Launch(RPC::Communicator::RemoteConnection::Id(), _object));
                        }

                    private:
                        DistributedServer& _parent;
                        const RPC::Object _object;
                    };
 
                public:
                    DistributedServer(const Core::NodeId& remoteConnection) 
                        : _client(Core::ProxyType<RPC::CommunicatorClient>::Create(remoteConnection, Core::ProxyType<Core::IIPCServer>(RPC::WorkerPoolInvokeServer())))
                        , _remoteServer(_client->Open<IRemoteInstantiation>(_T("DistributedServer"), ~0, 3000)) {
                    }
                    ~DistributedServer() {
                        if (_remoteServer != nullptr) {
                            _remoteServer->Release();
                        }
                        _client->Close(Core::infinite);
                    }

                public:
                    RPC::Communicator::RemoteConnection* Client (const RPC::Object& instance) {
                        // Core::ProxyType<RemoteLink> result = _clients.Instance<RemoteLink>(*this, instance);
                        // result->AddRef();
                        // return (result.operator->());
                        return (Core::ServiceType<RemoteLink>::Create<RPC::Communicator::RemoteConnection>(*this, instance));
                    }

                private:
                    uint32_t Launch(const uint32_t id, const RPC::Object& instance) 
                    {
                        uint32_t result = Core::ERROR_INVALID_DESIGNATOR;

                        if (_remoteServer == nullptr) {
                            result = Core::ERROR_ILLEGAL_STATE;
                        } else {
                            RPC::IEnvironmentIterator* environment = Core::Service<RPC::EnvironmentIterator>::Create<RPC::IEnvironmentIterator>(instance.Environments());

                            result = _remoteServer->Instantiate(
                                id,
                                instance.Locator(),
                                instance.ClassName(),
                                instance.Callsign(),
                                instance.Interface(),
                                instance.Version(),
                                instance.User(),
                                instance.Group(),
                                instance.SystemRootPath(),
                                instance.Threads(),
                                instance.Priority(),
                                instance.Configuration(),
                                environment);
                            }

                            return (result);
                        }

                private:
                    Core::ProxyType<RPC::CommunicatorClient> _client;
                    IRemoteInstantiation* _remoteServer;
                };

                // This class handles incoming request to instantiate plugins that do *not* have any configuration
                // here but will be insatntiated on request from a different Thunder plugin somewhere else. This is the 
                // class that gets called by the RemoteHost instance above!
                class HostingServer : public IRemoteInstantiation {
                public:
                    HostingServer(HostingServer&&) = delete;
                    HostingServer(const HostingServer&) = delete;
                    HostingServer& operator=(HostingServer&&) = delete;
                    HostingServer& operator=(const HostingServer&) = delete;

                    HostingServer(ServiceMap& parent, const CommunicatorServer& comms, const string& connector)
                        : _parent(parent)
                        , _comms(comms)
                        , _connector(connector)
                    {
                    }
                    ~HostingServer() override = default;

                public:
                    uint32_t Instantiate(
                        const uint32_t requestId,
                        const string& libraryName,
                        const string& className,
                        const string& callsign,
                        const uint32_t interfaceId,
                        const uint32_t version,
                        const string& user,
                        const string& group,
                        const string& systemRootPath,
                        const uint8_t threads,
                        const int8_t priority,
                        const string configuration,
                        RPC::IEnvironmentIterator* const& environments) override
                    {
                        uint32_t result = Core::ERROR_BAD_REQUEST;

                        if (callsign.empty() == false) {
                            Core::ProxyType<Service> service = _parent.GetService(callsign);

                            if (service.IsValid() == false) {
                                result = Core::ERROR_UNKNOWN_KEY;
                            }
                            else {
                                std::vector<RPC::Object::Environment> environmentList;
                                string persistentPath(_comms.PersistentPath());
                                string dataPath(_comms.DataPath());
                                string volatilePath(_comms.VolatilePath());

                                dataPath += callsign + '/';
                                persistentPath += callsign + '/';
                                volatilePath += callsign + '/';

                                if (environments != nullptr) {
                                    RPC::Environment data;
                                    while (environments->Next(data) == true) {
                                        ASSERT (data.Key.empty() == false);
                                        data.Value = service->Substitute(data.Value);
                                        environmentList.emplace_back(data);
                                    }
                                }

                                uint32_t id;
                                RPC::Config config(_connector, _comms.Application(), persistentPath, _comms.SystemPath(), _T(""), dataPath, volatilePath, _comms.AppPath(), _comms.ProxyStubPath(), _comms.PostMortemPath(), _comms.LinkerPaths());
                                RPC::Object instance(libraryName, className, callsign, interfaceId, version, user, group, threads, priority, RPC::Object::HostType::LOCAL, systemRootPath, _T(""), configuration, std::move(environmentList));
                                RPC::Communicator::Process process(requestId, config, instance);

                                result = process.Launch(id);
                            }
                        }
                        return (result);
                    }
                    uint32_t Kill (const uint32_t /* requestId */) override {
                        return (Core::ERROR_NONE);
                    }

                    BEGIN_INTERFACE_MAP(HostingServer)
                        INTERFACE_ENTRY(IRemoteInstantiation)
                    END_INTERFACE_MAP

                private:
                    ServiceMap& _parent;
                    const CommunicatorServer& _comms;
                    const string _connector;
                };
 
                class ProxyStubObserver : public Core::FileSystemMonitor::ICallback {
                public:
                    ProxyStubObserver() = delete;
                    ProxyStubObserver(ProxyStubObserver&&) = delete;
                    ProxyStubObserver(const ProxyStubObserver&) = delete;
                    ProxyStubObserver& operator=(ProxyStubObserver&&) = delete;
                    ProxyStubObserver& operator=(const ProxyStubObserver&) = delete;

                    ProxyStubObserver(CommunicatorServer& parent,const string& observableProxyStubPath)
                        : _parent(parent)
                        , _observerPath(observableProxyStubPath)  {
                        if (_observerPath.empty() == false) {
                            if (Core::FileSystemMonitor::Instance().Register(this, _observerPath) == false) {
                                _observerPath.clear();
                            }
                        }
                    }
                    ~ProxyStubObserver() override {
                        if (_observerPath.empty() == false) {
                            Core::FileSystemMonitor::Instance().Unregister(this, _observerPath);
                        }
                    }

                public:
                    bool IsValid() const {
                        return (_observerPath.empty() == false);
                    }
                    void Updated() override {
                        _parent.Reload(_observerPath);
                    }

                private:
                    CommunicatorServer& _parent;
                    string _observerPath;
                };

            public:
                CommunicatorServer() = delete;
                CommunicatorServer(CommunicatorServer&&) = delete;
                CommunicatorServer(const CommunicatorServer&) = delete;
                CommunicatorServer& operator=(CommunicatorServer&&) = delete;
                CommunicatorServer& operator=(const CommunicatorServer&) = delete;

                CommunicatorServer(
                    ServiceMap& parent,
                    const Core::NodeId& node,
                    const string& persistentPath,
                    const string& systemPath,
                    const string& dataPath,
                    const string& volatilePath,
                    const string& appPath,
                    const string& proxyStubPath,
                    const string& observableProxyStubPath,
                    const string& postMortemPath,
                    const std::vector<string>& linkerPaths,
                    const uint8_t softKillCheckWaitTime,
                    const uint8_t hardKillCheckWaitTime,
                    const bool delegatedReleases,
                    const Core::ProxyType<RPC::InvokeServer>& handler)
                    : RPC::Communicator(node, ProxyStubPathCreator(proxyStubPath, observableProxyStubPath), Core::ProxyType<Core::IIPCServer>(handler), _T("/"))
                    , _parent(parent)
                    , _persistentPath(persistentPath)
                    , _systemPath(systemPath)
                    , _dataPath(dataPath)
                    , _volatilePath(volatilePath)
                    , _appPath(appPath)
                    , _postMortemPath(postMortemPath)
#ifdef __WINDOWS__
                    , _application(_systemPath + EXPAND_AND_QUOTE(HOSTING_COMPROCESS))
#else
                    , _application(EXPAND_AND_QUOTE(HOSTING_COMPROCESS))
#endif
                    , _linkerPaths(linkerPaths)
                    , _adminLock()
                    , _requestObservers()
                    , _proxyStubObserver(*this, observableProxyStubPath)
                    , _deadProxiesProtection()
                    , _deadProxies()
                    , _hostingServer(parent, *this, _T("ToBeFilledIn"))
                    , _distributedServers()
                    , _job(*this)
                {
                    // Shall we enable the non-happy day functionality to cleanup Release on behalf of unexpected
                    // channel closes. Only for testing Buggy plugins, turn it off (false)!
                    // STRONG RECOMMENDATION TO HAVE THIS ACTIVE (TRUE)!!!
                    RPC::Administrator::Instance().DelegatedReleases(delegatedReleases);

                    RPC::Communicator::ForcedDestructionTimes(softKillCheckWaitTime, hardKillCheckWaitTime);

                    if (observableProxyStubPath.empty() == true) {
                        SYSLOG(Logging::Startup, (_T("Dynamic COMRPC disabled.")));
                    } else if (_proxyStubObserver.IsValid() == false) {
                        SYSLOG(Logging::Startup, (_T("Dynamic COMRPC failed. Can not observe: [%s]"), observableProxyStubPath.c_str()));
                    }
                }
                virtual ~CommunicatorServer()
                {
                    _job.Revoke();
                    Danglings::iterator pIndex(_deadProxies.begin());
                    while (pIndex != _deadProxies.end()) {
                        if (pIndex->second->Release() != Core::ERROR_DESTRUCTION_SUCCEEDED) {
                            TRACE(Trace::Warning, (_T("Potentially a Proxy leak on interface %d"), pIndex->first));
                        }
                        pIndex++;
                    }
                    _deadProxies.clear();

                    ASSERT(_requestObservers.size() == 0 && "Sink for ICOMLink::INotifications not unregistered!");
                    Observers::iterator index(_requestObservers.begin());
                    while (index != _requestObservers.end()) {
                        (*index)->Release();
                        index++;
                    }
                    _requestObservers.clear();
                }

            public:
                void* Create(uint32_t& connectionId, const RPC::Object& instance, const uint32_t waitTime, const string& dataPath, const string& persistentPath, const string& volatilePath, const string& extensionPath, const std::vector<string>& linkerPaths)
                {
                    return (RPC::Communicator::Create(connectionId, instance, RPC::Config(RPC::Communicator::Connector(), _application, persistentPath, _systemPath, extensionPath, dataPath, volatilePath, _appPath, RPC::Communicator::ProxyStubPath(), _postMortemPath, linkerPaths), waitTime));
                }
                const string& PersistentPath() const
                {
                    return (_persistentPath);
                }
                const string& SystemPath() const
                {
                    return (_systemPath);
                }
                const string& DataPath() const
                {
                    return (_dataPath);
                }
                const string& VolatilePath() const
                {
                    return (_volatilePath);
                }
                const string& AppPath() const
                {
                    return (_appPath);
                }
                const string& ProxyStubPath() const
                {
                    return (RPC::Communicator::ProxyStubPath());
                }
                const string& PostMortemPath() const
                {
                    return (_postMortemPath);
                }
                const string& Application() const
                {
                    return (_application);
                }
                const std::vector<string>& LinkerPaths() const
                {
                    return (_linkerPaths);
                }
                void Register(RPC::IRemoteConnection::INotification* sink)
                {
                    RPC::Communicator::Register(sink);
                }
                void Unregister(const RPC::IRemoteConnection::INotification* sink)
                {
                    RPC::Communicator::Unregister(sink);
                }
                void Register(IShell::ICOMLink::INotification* sink)
                {
                    ASSERT(sink != nullptr);

                    if (sink != nullptr) {

                        _adminLock.Lock();

                        Observers::iterator index = std::find(_requestObservers.begin(), _requestObservers.end(), sink);

                        ASSERT(index == _requestObservers.end());

                        if (index == _requestObservers.end()) {
                            sink->AddRef();
                            _requestObservers.push_back(sink);
                        }

                        _adminLock.Unlock();
                    }
                }
                void Unregister(const IShell::ICOMLink::INotification* sink)
                {
                    ASSERT(sink != nullptr);

                    if (sink != nullptr) {

                        _adminLock.Lock();

                        Observers::iterator index = std::find(_requestObservers.begin(), _requestObservers.end(), sink);

                        ASSERT(index != _requestObservers.end());

                        if (index != _requestObservers.end()) {
                            (*index)->Release();
                            _requestObservers.erase(index);
                        }

                        _adminLock.Unlock();
                    }
                }
                IRemoteInstantiation* Hosting() {
                    return (reinterpret_cast<IRemoteInstantiation*>(_hostingServer.QueryInterface(IRemoteInstantiation::ID)));
                }
                void Dispatch() {
                    // Oke time to notify the destruction of some proxies...
                    // We use a dedicated synchronisation object as we must make sure
                    // that the deadproxies are now not worked upon if we are evaluating
                    // the list, and if needed, extract one element from it.
                    // The addition to this list might be done by the communicator thread
                    // and this thread should always be deterministicly short locked. So 
                    // do not call anything that could potentially be undeteministic (or 
                    // even worse, use the communicator thread..
                    _deadProxiesProtection.Lock();
                    while (_deadProxies.empty() == false) {
                        std::pair<uint32_t, Core::IUnknown*> entry(std::move(_deadProxies.back()));
                        _deadProxies.pop_back();

                        // Now the communicator thread can continue! In the span of the lock
                        // there are *no* calls that are undeterministaic or mght require the
                        // communicator thread to safely continue.
                        _deadProxiesProtection.Unlock();

                        _parent.Dangling(entry.second, entry.first);

                        _adminLock.Lock();
                        for (IShell::ICOMLink::INotification* observer : _requestObservers) {
                            observer->Dangling(entry.second, entry.first);
                        }
                        _adminLock.Unlock();

                        // We reported the dangling to all interested. Drop ourr reference..
                        if (entry.second->Release() != Core::ERROR_DESTRUCTION_SUCCEEDED) {
                            TRACE(Trace::Warning, (_T("Potentially a Proxy leak on interface %d"), entry.first));
                        }
                        TRACE(Activity, (_T("Dangling resource cleanup of interface: 0x%X"), entry.first));

                        _deadProxiesProtection.Lock();
                    }
                    _deadProxiesProtection.Unlock();
                }

            void Open() {
                if (RPC::Communicator::Open(RPC::CommunicationTimeOut) != Core::ERROR_NONE) {
                    TRACE_L1("We can not open the RPC server. No out-of-process communication available. %d", __LINE__);
                } else {
                    // We need to pass the communication channel NodeId via an environment variable, for process,
                    // not being started by the rpcprocess...
                    Core::SystemInfo::SetEnvironment(string(CommunicatorConnector), RPC::Communicator::Connector());
                }
            }
            private:
                void Reload(const string& path) {
                    TRACE(Activity, (Core::Format(_T("Reloading ProxyStubs from %s."), path.c_str())));
                    RPC::Communicator::LoadProxyStubs(path);
                }
                string ProxyStubPathCreator(const string& proxyStubPath, const string& observableProxyStubPath) {
                    string concatenatedPath;

                    if (proxyStubPath.empty() == false) {
                        concatenatedPath = proxyStubPath;
                    }
                    if (observableProxyStubPath.empty() ==false) {
                        if (concatenatedPath.empty() == true) {
                            concatenatedPath = observableProxyStubPath;
                        }
                        else {
                            concatenatedPath = concatenatedPath + '|' + observableProxyStubPath;
                        }
                    }
                    return (concatenatedPath);
                }
                void* Acquire(const string& className, const uint32_t interfaceId, const uint32_t version) override
                {
                    return (_parent.Acquire(interfaceId, className, version));
                }
                void Dangling(Danglings&& danglingProxies) override
                {
                    _deadProxiesProtection.Lock();
                    _deadProxies.insert(_deadProxies.end(), std::make_move_iterator(danglingProxies.begin()), std::make_move_iterator(danglingProxies.end()));
                    _deadProxiesProtection.Unlock();
                    _job.Submit();
                }

                void Revoke(const Core::IUnknown* remote, const uint32_t interfaceId) override
                {
                    if (interfaceId == PluginHost::IPlugin::INotification::ID) {
                        const PluginHost::IPlugin::INotification* notification = remote->QueryInterface<const PluginHost::IPlugin::INotification>();

                        ASSERT(notification != nullptr);

                        _parent.Unregister(notification);
                        notification->Release();
                    }

                    _adminLock.Lock();

                    for (auto& observer : _requestObservers) {
                        PUSH_WARNING(DISABLE_WARNING_DEPRECATED_USE)
                        observer->Revoked(remote, interfaceId);
                        POP_WARNING()
                    }

                    _adminLock.Unlock();
                }
                RPC::Communicator::RemoteConnection* CreateStarter(const RPC::Config& config, const RPC::Object& instance) override
                {
                    RPC::Communicator::RemoteConnection* result = nullptr;

                    if (instance.Type() == RPC::Object::HostType::DISTRIBUTED) {
                        Core::NodeId remoteNode(instance.RemoteAddress());
                        if (remoteNode.IsValid() == true) {
                            Core::ProxyType<DistributedServer> connector = _distributedServers.Instance<DistributedServer>(remoteNode, remoteNode);
                            if (connector.IsValid() == true) {
                                result = connector->Client(instance);
                            }
                        }
                    }
                    else {
                        result = RPC::Communicator::CreateStarter(config, instance);
                    }

                    return result;
                }

                string JobIdentifier() const {
                    return(_T("Thunder::PluginHost::Server::ServiceMap::CommunicatorServer"));
                }

            private:
                ServiceMap& _parent;
                const string _persistentPath;
                const string _systemPath;
                const string _dataPath;
                const string _volatilePath;
                const string _appPath;
                const string _observableProxyStubPath;
                const string _postMortemPath;
                const string _application;
                std::vector<string> _linkerPaths;
                mutable Core::CriticalSection _adminLock;
                Observers _requestObservers;
                ProxyStubObserver _proxyStubObserver;
                Core::CriticalSection _deadProxiesProtection;
                Danglings _deadProxies;
                Core::SinkType<HostingServer> _hostingServer;
                Core::ProxyMapType<Core::NodeId, DistributedServer> _distributedServers;
                Core::WorkerPool::JobType<CommunicatorServer&> _job;
            };
            class SubSystems : public Core::IDispatch, public SystemInfo {
            private:
                class Job {
                public:
                    Job() = delete;
                    Job(Job&&) = delete;
                    Job(const Job&) = delete;
                    Job& operator=(Job&&) = delete;
                    Job& operator=(const Job&) = delete;

                    Job(SubSystems& parent)
                        : _parent(parent)
                    {
                    }
                    ~Job() = default;

                public:
                    void Dispatch() {
                        _parent.Evaluate();
                    }
                    string JobIdentifier() const {
                        return(_T("Thunder::PluginHost::Server::ServiceMap::SubSystems::Job"));
                    }

                private:
                    SubSystems& _parent;
                };

            public:
                SubSystems() = delete;
                SubSystems(SubSystems&&) = delete;
                SubSystems(const SubSystems&) = delete;
                SubSystems& operator=(SubSystems&&) = delete;
                SubSystems& operator=(const SubSystems&) = delete;

                PUSH_WARNING(DISABLE_WARNING_THIS_IN_MEMBER_INITIALIZER_LIST)
                SubSystems(ServiceMap* parent)
                    : SystemInfo(parent->Configuration(), this)
                    , _parent(*parent)
                    , _job(*this)
                {
                }
                POP_WARNING()
                ~SubSystems() override
                {
                    Core::ProxyType<Core::IDispatch> job(_job.Revoke());

                    if (job.IsValid()) {
                        _parent.WorkerPool().Revoke(job);
                        _job.Revoked();
                    }
                }

            private:
                void Dispatch() override
                {
                    static uint32_t previousState = 0;
                    uint32_t changedFlags = (previousState ^ Value());
                    previousState = Value();

                    if ((changedFlags & (1 << ISubSystem::NETWORK)) != 0) {
                         const_cast<PluginHost::Config&>(_parent.Configuration()).UpdateAccessor();
                    }

                    if ((changedFlags & (1 << ISubSystem::SECURITY)) != 0) {
                        _parent.Security(SystemInfo::IsActive(ISubSystem::SECURITY));
                    }

                    Core::ProxyType<Core::IDispatch> job(_job.Submit());
                    if (job.IsValid() == true) {
                        _parent.WorkerPool().Submit(job);
                    }
                }
                inline void Evaluate()
                {
                    _parent.Evaluate();
                }

            private:
                ServiceMap& _parent;
                Core::ThreadPool::JobType<Job> _job;
            };
            class SubSystemsControlled : public ISubSystem {
            public:
                SubSystemsControlled() = delete;
                SubSystemsControlled(SubSystemsControlled&&) = delete;
                SubSystemsControlled(const SubSystemsControlled&) = delete;
                SubSystemsControlled& operator=(SubSystemsControlled&&) = delete;
                SubSystemsControlled& operator=(const SubSystemsControlled&) = delete;

                SubSystemsControlled(SystemInfo& systemInfo, Server& server, Service* service)
                    : _systemInfo(systemInfo)
                    , _server(server)
                    , _service(service)
                {
                }
                ~SubSystemsControlled() override = default;

            public:
                Core::hresult Set(const ISubSystem::subsystem type, Core::IUnknown* information) override
                {
                    // This override attempts to block subsystem toggle calls that are not in CONTROLLED list of metadata.

                    Core::hresult result = Core::ERROR_BAD_REQUEST;
                    bool allowed = false;

                    if ((_service == nullptr) || (_service->Callsign() == _server.Controller()->Callsign())) {
                        allowed = true;
                    }
                    else {
                        const ISubSystem::subsystem searchType = (type < ISubSystem::NEGATIVE_START ? type
                            : static_cast<ISubSystem::subsystem>(type - ISubSystem::NEGATIVE_START));

                        const std::vector<ISubSystem::subsystem>& controls = _service->SubSystemControl();

                        allowed = (std::find(controls.begin(), controls.end(), searchType) != controls.end());
                    }

                    if (allowed == false) {
                        SYSLOG(Logging::Error, (_T("Toggling a non-controlled state %s is not allowed by plugin: %s"), Core::EnumerateType<ISubSystem::subsystem>(type).Data(), _service->Callsign().c_str()));
                        ASSERT(false && "Toggiling a non-controlled subsystem is not allowed");
                    }
                    else {
                        result = _systemInfo.Set(type, information);
                    }

                    return (result);
                }

            public:
                void Register(ISubSystem::INotification* notification) override
                {
                    _systemInfo.Register(notification);
                }
                void Unregister(ISubSystem::INotification* notification) override
                {
                    _systemInfo.Unregister(notification);
                }
                const Core::IUnknown* Get(const ISubSystem::subsystem type) const override
                {
                    return (_systemInfo.Get(type));
                }
                bool IsActive(const ISubSystem::subsystem type) const override
                {
                    return (_systemInfo.IsActive(type));
                }
                string BuildTreeHash() const override
                {
                    return (_systemInfo.BuildTreeHash());
                }
                string Version() const override
                {
                    return (_systemInfo.Version());
                }

            public:
                BEGIN_INTERFACE_MAP(SubSystemsControlled)
                    INTERFACE_ENTRY(PluginHost::ISubSystem)
                END_INTERFACE_MAP

            private:
                SystemInfo& _systemInfo;
                Server& _server;
                Service* _service;
            };
            class ConfigObserver : public Core::FileSystemMonitor::ICallback {
            public:
                ConfigObserver() = delete;
                ConfigObserver(ConfigObserver&&) = delete;
                ConfigObserver(const ConfigObserver&) = delete;
                ConfigObserver& operator=(ConfigObserver&&) = delete;
                ConfigObserver& operator=(const ConfigObserver&) = delete;

                ConfigObserver(ServiceMap& parent, const string& observableConfigPath)
                    : _parent(parent)
                    , _observerPath(observableConfigPath) {
                    if (_observerPath.empty() == false) {
                        if (Core::FileSystemMonitor::Instance().Register(this, _observerPath) == false) {
                            _observerPath.clear();
                        }
                    }
                }
                ~ConfigObserver() override {
                    if (_observerPath.empty() == false) {
                        Core::FileSystemMonitor::Instance().Unregister(this, _observerPath);
                    }
                }

            public:
                bool IsValid() const {
                    return (_observerPath.empty() == false);
                }
                void Updated() override {
                    _parent.ConfigReload(_observerPath);
                }

            private:
                ServiceMap& _parent;
                string _observerPath;
            };

            using Channels = std::vector<uint32_t>;

        public:
            ServiceMap() = delete;
            ServiceMap(ServiceMap&&) = delete;
            ServiceMap(const ServiceMap&) = delete;
            ServiceMap& operator=(ServiceMap&&) = delete;
            ServiceMap& operator=(const ServiceMap&) = delete;

            PUSH_WARNING(DISABLE_WARNING_THIS_IN_MEMBER_INITIALIZER_LIST)
            ServiceMap(Server& server)
                : _server(server)
                , _adminLock()
                , _notificationLock()
                , _services()
                , _notifiers()
                , _extendedNotifiers()
                , _engine(Core::ProxyType<RPC::InvokeServer>::Create(&(server._dispatcher)))
                , _processAdministrator(
                      *this,
                      server._config.Communicator(),
                      server._config.PersistentPath(),
                      server._config.SystemPath(),
                      server._config.DataPath(),
                      server._config.VolatilePath(),
                      server._config.AppPath(),
                      server._config.ProxyStubPath(),
                      server._config.ObservableProxyStubPath(),
                      server._config.PostMortemPath(),
                      server._config.LinkerPluginPaths(),
                      server._config.SoftKillCheckWaitTime(),
                      server._config.HardKillCheckWaitTime(),
                      server._config.DelegatedReleases(),
                      _engine)
                , _subSystems(this)
                , _authenticationHandler(nullptr)
                , _configObserver(*this, server._config.PluginConfigPath())
                , _shellObservers()
                , _channelObservers()
                , _opened()
                , _closed()
                , _job(*this)
                , _disablePluginAutoActivation(server._config.DisablePluginAutoActivation())
                , _prioritystartorder(server._config.AuthorizedExtensions())
            {
                if (server._config.PluginConfigPath().empty() == true) {
                    SYSLOG(Logging::Startup, (_T("Dynamic configs disabled.")));
                } else if (_configObserver.IsValid() == false) {
                    SYSLOG(Logging::Startup, (_T("Dynamic configs failed. Can not observe: [%s]"), server._config.PluginConfigPath().c_str()));
                }
                if (_disablePluginAutoActivation == true) {
                    SYSLOG(Logging::Startup, (_T("Plugin Auto Activation disabled.")));
                }
            }
            POP_WARNING()
            ~ServiceMap()
            {
                _job.Revoke();

                // Make sure all services are deactivated before we are killed (call Destroy on this object);
                ASSERT(_services.size() == 0);
            }

        public:
            inline string ControllerCallsign() const
            {
                return (_server.Controller()->Callsign());
            }
            inline void Security(const bool enabled)
            {
                _adminLock.Lock();

                if ((_authenticationHandler == nullptr) ^ (enabled == false)) {
                    if (_authenticationHandler == nullptr) {
                        // Let get the AuthentcationHandler.
                        _authenticationHandler = reinterpret_cast<IAuthenticate*>(QueryInterfaceByCallsign(IAuthenticate::ID, _subSystems.SecurityCallsign()));
                    } else {
                        // Remove the security from all the channels.
                        _server.SecurityRevoke(Configuration().Security());
                    }
                }

                _adminLock.Unlock();
            }
            inline ISecurity* Officer(const string& token)
            {
                ISecurity* result;

                _adminLock.Lock();

                if (_authenticationHandler != nullptr) {
                    result = _authenticationHandler->Officer(token);
                } else {
                    result = Configuration().Security();
                }

                _adminLock.Unlock();
                return (result);
            }
            inline void Submit(Core::ProxyType<Core::IDispatch>&& job) {
                _server.Submit(std::move(job));
            }
            inline uint32_t Submit(const uint32_t id, const Core::ProxyType<Core::JSON::IElement>& response)
            {
                Core::ProxyType<Server::Channel> entry(_server.Connection(id));
                
                if (entry.IsValid() == true) {
                    entry->Submit(response);
                    return (Core::ERROR_NONE);
                }
                return (Core::ERROR_UNAVAILABLE);
            }
            inline SystemInfo& SubSystemInfo()
            {
                return (_subSystems);
            }
            inline const SystemInfo& SubSystemInfo() const
            {
                return (_subSystems);
            }
            inline ISubSystem* SubSystemsInterface(Service* service = nullptr)
            {
                return (Core::ServiceType<SubSystemsControlled>::Create<ISubSystem>(_subSystems, _server, service));
            }
            void Initialize(const string& callsign, PluginHost::IShell* entry)
            {
                _notifiers.Notify(callsign, entry, &PluginHost::IPlugin::ILifeTime::Initialize);
            }
            void Deinitialized(const string& callsign, PluginHost::IShell* entry)
            {
                _notifiers.Notify(callsign, entry, &PluginHost::IPlugin::ILifeTime::Deinitialized);
            }
            void Activated(const string& callsign, PluginHost::IShell* entry)
            {
                _notifiers.Notify(callsign, entry, &PluginHost::IPlugin::INotification::CancelableActivated);
            }
            void Deactivated(const string& callsign, PluginHost::IShell* entry)
            {
                _notifiers.Notify(callsign, entry, &PluginHost::IPlugin::INotification::CancelableDeactivated);
            }
            void Unavailable(const string& callsign, PluginHost::IShell* entry)
            {
                _notifiers.Notify(callsign, entry, &PluginHost::IPlugin::INotification::CancelableUnavailable);
            }
#ifdef HIBERNATE_SUPPORT_ENABLED
            void Hibernated(const string& callsign, PluginHost::IShell* entry)
            {
                _extendedNotifiers.Notify(callsign, entry, &PluginHost::IPlugin::INotificationExtended::CancelableHibernated);
            }
#endif // HIBERNATE_SUPPORT_ENABLED
            void Destroyed(const string& callsign, PluginHost::IShell* entry)
            {
                _extendedNotifiers.Notify(callsign, entry, &PluginHost::IPlugin::INotificationExtended::CancelableDestroyed);
            }
            void StateControlStateChange(const string& callsign, const IStateControl::state state)
            {
                _server.StateControlStateChange(callsign, state);       
            }
            void Created(const string& callsign, PluginHost::IShell* entry) {
                _notificationLock.Lock();
                for (auto observer : _shellObservers) {
                    observer->Created(callsign, entry);
                }
                _notificationLock.Unlock();
            }
            void Destroy(const string& callsign, PluginHost::IShell* entry) {
                _notificationLock.Lock();
                for (auto observer : _shellObservers) {
                    observer->Destroy(callsign, entry);
                }
                _notificationLock.Unlock();

            }
            void Register(PluginHost::IPlugin::INotification* sink, const Core::OptionalType<string>& callsign = {})
            {
                bool registered = false;

                if (callsign.IsSet() == true) {
                    registered = _notifiers.Add(sink, callsign.Value());
                }
                else {
                    registered = _notifiers.Add(sink);
                }

                if (registered == true) {
                    if (Snapshot(sink, callsign) == false) {
                        if (callsign.IsSet() == true) {
                            _notifiers.Remove(sink, callsign.Value());
                        } else {
                            _notifiers.Remove(sink);
                        }
                    }
                }
            }
            void Register(PluginHost::IPlugin::INotificationExtended* sink, const Core::OptionalType<string>& callsign = {})
            {
                if (callsign.IsSet() == true) {
                    _extendedNotifiers.Add(sink, callsign.Value());
                }
                else {
                    _extendedNotifiers.Add(sink);
                }
            }
            void Unregister(const PluginHost::IPlugin::INotification* sink, const Core::OptionalType<string>& callsign = {})
            {
                if (callsign.IsSet() == true) {
                    _notifiers.Remove(sink, callsign.Value());
                } else {
                    _notifiers.Remove(sink);
                }
            }
            void Unregister(const PluginHost::IPlugin::INotificationExtended* sink, const Core::OptionalType<string>& callsign = {})
            {
                if (callsign.IsSet() == true) {
                    _extendedNotifiers.Remove(sink, callsign.Value());
                } else {
                    _extendedNotifiers.Remove(sink);
                }
            }
            void Register(IPlugin::INotification* sink, const uint32_t interface_id)
            {
                if( _notifiers.Add(sink, interface_id)  == true) {
                    if( Snapshot(sink, interface_id) == false) {
                        _notifiers.Remove(sink, interface_id);
                    }   
                }
            }
            void Unregister(IPlugin::INotification* sink, const uint32_t interface_id)
            {
                _notifiers.Remove(sink, interface_id);
            }
            void Register(IPlugin::INotificationExtended* sink, const uint32_t interface_id)
            {
                _extendedNotifiers.Add(sink, interface_id);
            }
            void Unregister(IPlugin::INotificationExtended* sink, const uint32_t interface_id)
            {
                _extendedNotifiers.Remove(sink, interface_id);
            }
            inline void* QueryInterfaceByCallsign(const uint32_t id, const string& name)
            {
                void* result = nullptr;

                const string callsign(name.empty() == true ? _server.Controller()->Callsign() : name);

                Core::ProxyType<IShell> service;

                if (FromIdentifier(callsign, service) == Core::ERROR_NONE) {
                    result = service->QueryInterface(id);
                }

                return (result);
            }

            void* Instantiate(RPC::Object& object, const uint32_t waitTime, uint32_t& sessionId, const string& dataPath, const string& persistentPath, const string& volatilePath, const string& extensionPath, const std::vector<string>& linkerPaths)
            {
                return (_processAdministrator.Create(sessionId, object, waitTime, dataPath, persistentPath, volatilePath, extensionPath, linkerPaths));
            }
            void Destroy(const uint32_t id) {
                _processAdministrator.Destroy(id);
            }
            void Register(RPC::IRemoteConnection::INotification* sink)
            {
                _processAdministrator.Register(sink);
            }
            void Unregister(const RPC::IRemoteConnection::INotification* sink)
            {
                _processAdministrator.Unregister(sink);
            }
            void Register(IShell::ICOMLink::INotification* sink)
            {
                _processAdministrator.Register(sink);
            }
            void Unregister(const IShell::ICOMLink::INotification* sink)
            {
                _processAdministrator.Unregister(sink);
            }
            void Register(IShell::IConnectionServer::INotification* sink)
            {
                _notificationLock.Lock();

                ASSERT(std::find(_channelObservers.begin(), _channelObservers.end(), sink) == _channelObservers.end());

                _channelObservers.push_back(sink);

                ASSERT(sink != nullptr);
                sink->AddRef();

                _server.Visit([sink](const Channel& channel) {
                        if (channel.IsOpen() == true) {
                            sink->Opened(channel.Id());
                        }
                    });

                _notificationLock.Unlock();
            }
            void Unregister(const IShell::IConnectionServer::INotification* sink)
            {
                _notificationLock.Lock();

                ChannelObservers::iterator index(std::find(_channelObservers.begin(), _channelObservers.end(), sink));

                ASSERT(index != _channelObservers.end());

                if (index != _channelObservers.end()) {
                    (*index)->Release();
                    _channelObservers.erase(index);
                }

                _notificationLock.Unlock();
            }
            void Register(Exchange::Controller::IShells::INotification* sink) {
                _notificationLock.Lock();

                // Make sure a sink is not registered multiple times.
                ShellNotifiers::iterator index(std::find(_shellObservers.begin(), _shellObservers.end(), sink));
                ASSERT(index == _shellObservers.end());

                if (index == _shellObservers.end()) {
                    _shellObservers.push_back(sink);
                    sink->AddRef();

                    for (const std::pair<const string, Core::ProxyType<Service>>& entry : _services) {
                        sink->Created(entry.first, entry.second.operator->());
                        // Report any composit plugins that are active..
                        entry.second->Composits().Visit([&](const string& callsign, IShell* proxy) {
                            sink->Created(callsign, proxy);
                        });
                    }
                }

                _notificationLock.Unlock();
            }
            void Unregister(Exchange::Controller::IShells::INotification* sink) {
                _notificationLock.Lock();

                ShellNotifiers::iterator index(std::find(_shellObservers.begin(), _shellObservers.end(), sink));

                // Make sure you do not unregister something you did not register !!!
                ASSERT(index != _shellObservers.end());

                if (index != _shellObservers.end()) {
                    (*index)->Release();
                    _shellObservers.erase(index);
                }

                _notificationLock.Unlock();
            }
            RPC::IRemoteConnection* RemoteConnection(const uint32_t connectionId)
            {
                return (connectionId != 0 ? _processAdministrator.Connection(connectionId) : nullptr);
            }
            inline Core::ProxyType<Service> Insert(const Plugin::Config& configuration, const Service::mode mode, const bool thunderExtension)
            {
                // Whatever plugin is needse, we at least have our Metadata plugin available (as the first entry :-).
                Core::ProxyType<Service> newService;
                
                if (thunderExtension == false) {
                    newService = Core::ProxyType<Service>::Create(Configuration(), configuration, *this, mode, _engine);
                }
                else
                {
                    newService = Core::ProxyType<Service>(Core::ProxyType<ThunderExtensionService>::Create(Configuration(), configuration, *this, mode, _engine ));
                }

                if (newService.IsValid() == true) {
                    _adminLock.Lock();

                    // there cannot be a duplicate...
                    if (_services.find(configuration.Callsign.Value()) == _services.end()) {
                        // Fire up the interface. Let it handle the messages.
                        _services.insert(std::pair<const string, Core::ProxyType<Service>>(configuration.Callsign.Value(), newService));
                        _adminLock.Unlock();
                    }
                    else {
                        _adminLock.Unlock();
                        SYSLOG(Logging::Error, (_T("Plugin with callsign [%s] already exists, will be ignored"), configuration.Callsign.Value().c_str()));
                    }
               }

                return (newService);
            }
            inline uint32_t Clone(const Core::ProxyType<IShell>& originalShell, const string& newCallsign, Core::ProxyType<IShell>& newService)
            {
                uint32_t result = Core::ERROR_GENERAL;
                const Core::ProxyType<Service> original = Core::ProxyType<Service>(originalShell);

                ASSERT(original.IsValid());

                _adminLock.Lock();

                if ((original.IsValid() == true) && (_services.find(newCallsign) == _services.end()) && (original->Cloneable() == true)) {
                    // Copy original configuration
                    Plugin::Config newConfiguration(original->Configuration());
                    newConfiguration.Callsign = newCallsign;

                    Core::ProxyType<Service> clone = Core::ProxyType<Service>::Create(Configuration(), newConfiguration, *this, Service::mode::CLONED, _engine);

                    if (clone.IsValid() == true) {
                        // Fire up the interface. Let it handle the messages.
                        _services.emplace(
                            std::piecewise_construct,
                            std::forward_as_tuple(newConfiguration.Callsign.Value()),
                            std::forward_as_tuple(clone));

                        clone->Evaluate();
                        newService = Core::ProxyType<IShell>(clone);

                        result = Core::ERROR_NONE;
                    }
                    _adminLock.Unlock();
                }
                else {
                    _adminLock.Unlock();
                    string origname("unknown");
                    if (original.IsValid() == true) {
                        origname = original->Callsign();
                    }
                    SYSLOG(Logging::Error, (_T("Cannot clone plugin [%s] into [%s]"), origname.c_str(), newCallsign.c_str()));
                }

                return (result);
            }
            inline void Destroy(const string& callSign)
            {
                _adminLock.Lock();

                // First stop all services running ...
                Plugins::iterator index(_services.find(callSign));

                if (index != _services.end()) {

                    if (index->second->Type() == Service::mode::CLONED) {

                        index->second->Destroy();
                        _services.erase(index);
                        _adminLock.Unlock();
                    } else {
                        _adminLock.Unlock();
                        SYSLOG(Logging::Error, (_T("Could not destroy plugin [%s], it was not cloned "), callSign.c_str()));
                    }
                } else {
                    _adminLock.Unlock();
                    SYSLOG(Logging::Error, (_T("Could not destroy plugin [%s], it was not found "), callSign.c_str()));
                }

            }
            inline Core::ProxyType<Service> GetService(const string& callsign)
            {
                Core::ProxyType<Service> service;
                for (std::pair<const string, Core::ProxyType<Service>>& entry : _services) {
                    if (entry.first == callsign) {
                        service = entry.second;
                        break;
                    }
                }
                return service;
            }
            inline Iterator Services()
            {
                Shells workingList;

                Core::SafeSyncType<Core::CriticalSection> lock(_adminLock);

                workingList.reserve(_services.size());

                for (const std::pair<const string, Core::ProxyType<Service>>& entry : _services) {
                    workingList.emplace(std::piecewise_construct,
                        std::make_tuple(entry.first),
                        std::make_tuple(entry.second->QueryInterface<PluginHost::IShell>()));

                    // Report any composit plugins that are active..
                    entry.second->Composits().Visit([&](const string& callsign, IShell* proxy) {
                        proxy->AddRef();
                        workingList.emplace(std::piecewise_construct,
                            std::make_tuple(callsign),
                            std::make_tuple(proxy));
                    });
                }

                return (Iterator(std::move(workingList)));
            }
            inline void Notification(const string& callsign, const string& jsonrpc_event, const string& message)
            {
                _server.Notification(callsign, jsonrpc_event, message);
            }
            void GetMetadata(Core::JSON::ArrayType<Metadata::Service>& metaData) const
            {
                std::vector<Core::ProxyType<Service>> workingList;

                _adminLock.Lock();

                workingList.reserve(_services.size());

                for (const auto& entry : _services) {

                    std::vector<Core::ProxyType<Service>>::iterator index = workingList.begin();

                    while ((index != workingList.end()) && ((*index)->Callsign() < entry.first)) {
                        index++;
                    }
                    workingList.insert(index, entry.second);
                }

                _adminLock.Unlock();

                for (const Core::ProxyType<Service>& service : workingList) {

                    service->GetMetadata(metaData.Add());
                    std::vector<std::pair<string, string>> locals;

                    // Report any composit plugins that are active..
                    service->Composits().Visit([&](const string& callsign, IShell* proxy) {
                        string metadata;
                        std::vector<std::pair<string, string>>::iterator index = locals.begin();
                        while ((index != locals.end()) && (index->first < callsign)) {
                            index++;
                        }

                        proxy->Metadata(metadata);
                        locals.insert(index, std::pair<string,string>(callsign, metadata));
                    });

                    for (const auto& entry : locals) {
                        metaData.Add().FromString(entry.second);
                    }
                }
            }
            void GetMetadata(Core::JSON::ArrayType<Metadata::Channel>& metaData) const
            {
                _adminLock.Lock();
                _processAdministrator.Visit([&](const RPC::Communicator::Client& element)
                    {
                        Metadata::Channel& entry = metaData.Add();
                        entry.ID = element.Extension().Id();

                        entry.Activity = element.Source().IsOpen();
                        entry.State = Metadata::Channel::state::COMRPC;
                        entry.Name = element.Extension().Origin();
                        entry.Remote = element.Source().RemoteId();
                    });

                for (const auto& entry : _services) {
                    entry.second->COMServer().Visit([&](const RPC::Communicator::Client& element)
                        {
                            Metadata::Channel& entry = metaData.Add();
                            entry.ID = element.Extension().Id();

                            entry.Activity = element.Source().IsOpen();
                            entry.State = Metadata::Channel::state::COMRPC;
                            entry.Name = element.Extension().Origin();
                            entry.Remote = element.Source().RemoteId();
                        });
                }

                _adminLock.Unlock();
            }

            uint32_t FromIdentifier(const string& composite, const string& callsign, Core::ProxyType<IShell>& service)
            {
                uint32_t result = Core::ERROR_NOT_EXIST;

                _adminLock.Lock();

                auto it = _services.find(composite);

                if (it != _services.end()) {
                    ASSERT(it->second != nullptr);

                    service = it->second->Composits().Source(callsign);

                    if (service.IsValid() == true) {
                        result = Core::ERROR_NONE;
                    }
                }

                _adminLock.Unlock();

                return (result);
            }

            uint32_t FromIdentifier(const string& callsign, Core::ProxyType<IShell>& service)
            {
                uint32_t result = Core::ERROR_NOT_EXIST;

                _adminLock.Lock();

                Plugins::const_iterator it;

#ifdef __ACCEPT_VERSION_IN_CALLSIGN__
                // JSON-RPC version number has no meaning here, but such syntax was previously accidentally allowed.
                const uint16_t length = static_cast<uint16_t>(callsign.length());
                if ((length > 2) && (callsign[length - 2] == TCHAR('.')) && (::isdigit(callsign[length - 1])) != 0) {
                    TRACE_L1("Ignoring version number in callsign '%s'", callsign.c_str());
                    SYSLOG(Logging::Notification, (_T("Version number not expected in a callsign ('%s'), ignored!"), callsign.c_str()));
                    it = _services.find(string(callsign.data(), (length - 2)));
                } else
#endif // __ACCEPT_VERSION_IN_CALLSIGN__

                it = _services.find(callsign);

                if (it != _services.end()) {
                    ASSERT(it->second != nullptr);

                    service = Core::ProxyType<IShell>(it->second);
                    result = Core::ERROR_NONE;
                }

                _adminLock.Unlock();

                return (result);
            }
            inline const PluginHost::Config& Configuration() const
            {
                return _server.Configuration();
            }
            void Evaluate()
            {
                _adminLock.Lock();

                Plugins::iterator index(_services.begin());

                RecursiveNotification(index);
            }

            uint32_t FromLocator(const string& identifier, Core::ProxyType<Service>& service, PluginHost::Request::mode& callType);

            void Open(std::vector<PluginHost::ISubSystem::subsystem>& externallyControlled);
            void Startup();
            void Close();
            void Destroy();
            void ActivateService(Core::ProxyType<PluginHost::Server::Service>& service);
            bool AutoActivateAllowed(Core::ProxyType<PluginHost::Server::Service>& service) const;

            void Opened(const uint32_t id)
            {
                _adminLock.Lock();
                _opened.push_back(id);
                _adminLock.Unlock();

                _job.Submit();
            }
            void Closed(const uint32_t id)
            {
                _adminLock.Lock();
                Channels::iterator index(std::find(_opened.begin(), _opened.end(), id));
                if (index != _opened.end()) {
                    _opened.erase(index);
                }
                else {
                    _closed.push_back(id);
                }
                _adminLock.Unlock();

                _job.Submit();
            }

        private:
            void Dangling(const Core::IUnknown* remote, const uint32_t interfaceId)
            {
                Core::IUnknown* result = nullptr;

                if (interfaceId == PluginHost::IPlugin::INotification::ID) {
                    _notifiers.RemoveAll(remote);
                }
                else if (interfaceId == PluginHost::IPlugin::INotificationExtended::ID) {
                    _extendedNotifiers.RemoveAll(remote);
                }
                else if (interfaceId == IShell::IConnectionServer::INotification::ID) {

                    _notificationLock.Lock();

                    ChannelObservers::iterator index(_channelObservers.begin());

                    while ((result == nullptr) && (index != _channelObservers.end())) {
                        if (static_cast<Core::IUnknown*>(*index) != remote) {
                            index++;
                        }
                        else {
                            result = *index;
                            ASSERT(result != nullptr);
                            _channelObservers.erase(index);
                        }
                    }

                    _notificationLock.Unlock();
                }
                else if (interfaceId == Exchange::Controller::IShells::INotification::ID) {
                    _notificationLock.Lock();

                    ShellNotifiers::iterator index(_shellObservers.begin());

                    while ((result == nullptr) && (index != _shellObservers.end())) {
                        if (static_cast<Core::IUnknown*>(*index) != remote) {
                            index++;
                        }
                        else {
                            result = *index;
                            ASSERT(result != nullptr);
                            _shellObservers.erase(index);
                        }
                    }

                    _notificationLock.Unlock();
                }

                if (result != nullptr) {
                    result->Release();
                }
            }
            void ConfigReload(const string& configs) {
                // Oke lets check the configs we are observing :-)
                Core::Directory pluginDirectory(configs.c_str(), _T("*.json"));

                while (pluginDirectory.Next() == true) {
                    Core::File file(pluginDirectory.Current());

                    if (file.IsDirectory() == false) {
                        if (file.Open(true) == false) {
                            SYSLOG(Logging::Fatal, (_T("Plugin config file [%s] could not be opened."), file.Name().c_str()));
                        }
                        else {
                            Plugin::Config pluginConfig;
                            Core::OptionalType<Core::JSON::Error> error;
                            pluginConfig.IElement::FromFile(file, error);
                            if (error.IsSet() == true) {
                                SYSLOG(Logging::ParsingError, (_T("Parsing failed with %s"), ErrorDisplayMessage(error.Value()).c_str()));
                            }
                            else if ((pluginConfig.ClassName.Value().empty() == true) || (pluginConfig.Locator.Value().empty() == true)) {
                                SYSLOG(Logging::Fatal, (_T("Plugin config file [%s] does not contain classname or locator."), file.Name().c_str()));
                            }
                            else {
                                if (pluginConfig.Callsign.Value().empty() == true) {
                                    pluginConfig.Callsign = Core::File::FileName(file.FileName());
                                }

                                Insert(pluginConfig, Service::mode::DYNAMIC, false);
                            }
                            file.Close();
                        }
                    }
                }
            }
            void Remove(const string& connector) const
            {
                // This is already locked by the callee, so safe to operate on the map..
                RemoteInstantiators::const_iterator index(_instantiators.find(connector));

                if (index == _instantiators.cend()) {
                    _instantiators.erase(index);
                }
            }
            void* Acquire(const uint32_t interfaceId, const string& className, const uint32_t version)
            {
                void* result = nullptr;

                if ((interfaceId == PluginHost::IRemoteInstantiation::ID) && (version == static_cast<uint32_t>(~0))) {
                    result = _processAdministrator.Hosting();
                } else {
                    result = QueryInterfaceByCallsign(interfaceId, className);
                }

                return (result);
            }
            void RecursiveNotification(Plugins::iterator& index)
            {
                if (index != _services.end()) {
                    Core::ProxyType<Service> element(index->second);
                    index++;
                    RecursiveNotification(index);
                    element->Evaluate();
                } else {
                    _adminLock.Unlock();
                }
            }
            inline Core::WorkerPool& WorkerPool()
            {
                return (_server.WorkerPool());
            }

            friend class Core::ThreadPool::JobType<ServiceMap&>;

            string JobIdentifier() const {
                return(_T("Thunder::PluginHost::Server::ServiceMap"));
            }

            void Dispatch()
            {
                _adminLock.Lock();
                Channels opened; opened.swap(_opened);
                Channels closed; closed.swap(_closed);
                _adminLock.Unlock();

                _notificationLock.Lock();

                for (uint32_t id : opened) {
                    for (auto& sink : _channelObservers) {
                        sink->Opened(id);
                    }
                }

                for (uint32_t id : closed) {
                    for (auto& sink : _channelObservers) {
                        sink->Closed(id);
                    }
                }

                _notificationLock.Unlock();
            }

        private:
            Server& _server;
            mutable Core::CriticalSection _adminLock;
            Core::CriticalSection _notificationLock;
            Plugins _services;
            mutable RemoteInstantiators _instantiators;
            Notifiers<PluginHost::IPlugin::INotification> _notifiers;
            Notifiers<PluginHost::IPlugin::INotificationExtended> _extendedNotifiers;
            Core::ProxyType<RPC::InvokeServer> _engine;
            CommunicatorServer _processAdministrator;
            Core::SinkType<SubSystems> _subSystems;
            IAuthenticate* _authenticationHandler;
            ConfigObserver _configObserver;
            ShellNotifiers _shellObservers;
            ChannelObservers _channelObservers;
            Channels _opened;
            Channels _closed;
            Core::WorkerPool::JobType<ServiceMap&> _job;
            bool _disablePluginAutoActivation;
            std::vector<string> _prioritystartorder;
        };

        // Connection handler is the listening socket and keeps track of all open
        // Links. A Channel is identified by an ID, this way, whenever a link dies
        // (is closed) during the service process, the ChannelMap will
        // not find it and just "flush" the presented work.
        class Channel : public PluginHost::Channel {
        public:
            class Job : public Core::IDispatch {
            public:
                Job(Job&&) = delete;
                Job(const Job&) = delete;
                Job& operator=(Job&&) = delete;
                Job& operator=(const Job&) = delete;

                Job()
                    : _ID(~0)
                    , _server(nullptr)
                    , _service()
                {
                }
                ~Job() override
                {
                    ASSERT(_service.IsValid() == false);
                    _server = nullptr;
                }

            public:
                void Close()
                {
                    TRACE(Activity, (_T("HTTP Request with direct close on [%d]"), _ID));
                    ASSERT(_server != nullptr);
                    Core::ProxyType<Channel> channel(_server->Connection(_ID));
                    if (channel.IsValid() == true) {
                        channel->Close(0);
                    }
                }
                bool HasService() const
                {
                    return (_service.IsValid());
                }
                const Service& GetService() const
                {
                    ASSERT(HasService() == true);
                    return *_service;
                }
                Service& GetService()
                {
                    ASSERT(HasService() == true);
                    return *_service;
                }
                void Clear()
                {
                    _ID = ~0;
                    if (_service.IsValid() == true) {
                        _service.Release();
                    }
                }
                void Set(const uint32_t id, Server* server, Core::ProxyType<Service>& service)
                {
                    ASSERT(_service.IsValid() == false);
                    ASSERT(_ID == static_cast<uint32_t>(~0));
                    ASSERT(id != static_cast<uint32_t>(~0));

                    _ID = id;
                    _service = service;
                    _server = server;
                }
                string Process(const string& message)
                {
                    string result;
                    ASSERT(_service.IsValid() == true);
                    REPORT_PRIORITY_DURATION_WARNING( { result = _service->Inbound(_ID, message); }, WarningReporting::TooLongInvokeMessage, message);
                    return result;
                }
                Core::ProxyType<Core::JSONRPC::Message> Process(const string& token, const Core::ProxyType<Core::JSONRPC::Message>& message)
                {
                    Core::ProxyType<Core::JSONRPC::Message> result;

                    ASSERT(message.IsValid() == true);
                    ASSERT(_service.IsValid() == true);

                    message->ImplicitCallsign(_service->Callsign());

                    #if THUNDER_PERFORMANCE
                    Core::ProxyType<TrackingJSONRPC> tracking(message);
                    ASSERT(tracking.IsValid() == true);
                    tracking->Dispatch();
                    #endif

                    REPORT_PRIORITY_DURATION_WARNING( { result = _service->Invoke(_ID, token, *message); }, WarningReporting::TooLongInvokeMessage, *message);

                    #if THUNDER_PERFORMANCE
                    tracking->Execution();
                    #endif

                    return result;
                }
                Core::ProxyType<Web::Response> Process(const Core::ProxyType<Web::Request>& message)
                {
                    ASSERT(message.IsValid() == true);
                    ASSERT(_service.IsValid() == true);

                    Core::ProxyType<Web::Response> result;
                    REPORT_PRIORITY_DURATION_WARNING( { result = _service->Process(*message); }, WarningReporting::TooLongInvokeMessage, *message);
                    return result;
                }
                Core::ProxyType<Core::JSON::IElement> Process(const Core::ProxyType<Core::JSON::IElement>& message)
                {
                    ASSERT(message.IsValid() == true);
                    ASSERT(_service.IsValid() == true);

                    Core::ProxyType<Core::JSON::IElement> result;
                    REPORT_PRIORITY_DURATION_WARNING( { result = _service->Inbound(_ID, message); }, WarningReporting::TooLongInvokeMessage, *message);
                    return result;
                }
                template <typename PACKAGE>
                void Submit(PACKAGE package)
                {
                    ASSERT(_server != nullptr);
                   
                    Core::ProxyType<Channel> channel(_server->Connection(_ID));
                    if (channel.IsValid() == true) {
                        channel->Submit(package);
                    }
                }
                void RequestClose() {
                    ASSERT(_server != nullptr);
                    Core::ProxyType<Channel> channel (_server->Connection(_ID));
                    if (channel.IsValid() == true) {
                        channel->RequestClose();
                    }
                }
                string Callsign() const {
                    ASSERT(_service.IsValid() == true);
                    return _service->Callsign();
                }
                bool IsLoopbackConnection() const
                {
                    ASSERT(_server != nullptr);

                    Core::ProxyType<Channel> channel(_server->Connection(_ID));

                    return ((channel.IsValid() == true) && (channel->Link().RemoteNode().IsLocalInterface() == true));
                }
                void Completed() {
                    ASSERT(_ID != static_cast<uint32_t>(~0));
                    ASSERT(_server != nullptr);
                    ASSERT(_service.IsValid() == true);

                    // Oke, Job is completed, maybe time for a new one ?
                    // Let the Service (aka Plugin) know a request has been handled..
                    _service->Pop();

                    // Let the channel now a request for this channel has been handled...
                    Core::ProxyType<Channel> channel(_server->Connection(_ID));
                    if (channel.IsValid() == true) {
                        channel->Pop();
                    }

                    // Clear the object for re-use..
                    Clear();
                }
            private:
                uint32_t _ID;
                Server* _server;
                Core::ProxyType<Service> _service;
            };

        private:
            class WebRequestJob : public Job {
            public:
                WebRequestJob(WebRequestJob&&) = delete;
                WebRequestJob(const WebRequestJob&) = delete;
                WebRequestJob& operator=(WebRequestJob&&) = delete;
                WebRequestJob& operator=(const WebRequestJob&) = delete;

                WebRequestJob()
                    : Job()
                    , _request()
                    , _jsonrpc(false)
                {
                }
                ~WebRequestJob() override
                {
                    ASSERT(_request.IsValid() == false);
                }

            public:
                Core::ProxyType<Web::Response> Set(const uint32_t id, Server* server, Core::ProxyType<Service>& service, Core::ProxyType<Web::Request>& request, const string& token, const bool JSONRPC)
                {
                    Core::ProxyType<Web::Response> response;

                    ASSERT(_request.IsValid() == false);

                    if (JSONRPC == true) {
                        if ((request->Verb != Request::HTTP_POST) || (request->HasBody() != true)) {
                            response = IFactories::Instance().Response();
                            response->ErrorCode = Web::STATUS_METHOD_NOT_ALLOWED;
                            response->Message = _T("JSON-RPC only supported via POST request with a body");
                        }
                        else {
                            Core::ProxyType<Web::JSONRPC::Body> message(request->Body<Web::JSONRPC::Body>());

                            if (message.IsValid() == false) {
                                response = IFactories::Instance().Response();
                                response->ErrorCode = Web::STATUS_BAD_REQUEST;
                                response->Message = _T("Expected a JSONRPC body recieved something else.");
                            }
                            else if (message->IsSet() == false) {
                                response = IFactories::Instance().Response();
                                response->ErrorCode = Web::STATUS_METHOD_NOT_ALLOWED;
                                response->Message = _T("JSON-RPC only supported via POST request");
                            }
                            else if ((message->Report().IsSet() == true) || (message->IsComplete() == false)) {
                                // Looks like we have a corrupted message.. Respond if posisble, with an error
                                response = IFactories::Instance().Response();

                                response->ErrorCode = Web::STATUS_BAD_REQUEST;
                                response->Message = _T("JSON was incorrectly formatted");

                                // If we also do not have an id, we can not return a suitable JSON message!
                                if (message->Recorded().IsSet() == true) {
                                    message->Id = message->Recorded().Value();
                                    message->Error.Text = message->Report().Value().Message();
                                }
                                else if (message->IsComplete() == true) {
                                    message->Id.Null(true);
                                    message->Error.Text = message->Report().Value().Message();
                                }
                                else if (message->Id.IsSet() == false) {
                                    message->Clear();
                                    message->Id.Null(true);
                                    message->Error.Text = _T("Incomplete JSON send");
                                }
                                else {
                                    uint32_t id_ = message->Id.Value();
                                    message->Clear();
                                    message->Id = id_;
                                    message->Error.Text = _T("Incomplete JSON send");
                                }

                                message->Error.SetError(Core::ERROR_PARSE_FAILURE);
                                response->Body(Core::ProxyType<Web::IBody>(message));
                            }
                        }
                    }

                    if (response.IsValid() == false) {
                        Job::Set(id, server, service);

                        _request = request;
                        _jsonrpc = JSONRPC;
                        _token = token;
                    }
                    return (response);
                }
                void Dispatch() override
                {
                    ASSERT(_request.IsValid());
                    ASSERT(Job::HasService() == true);

                    Core::ProxyType<Web::Response> response;

                    if (_jsonrpc == false) {
                        response = Job::Process(_request);
                        if (response.IsValid() == false) {
                            response = IFactories::Instance().Response();
                            response->ErrorCode = Web::STATUS_INTERNAL_SERVER_ERROR;
                            response->Message = _T("There is no response from the requested service.");
                        }
                    }
                    else {
                        Core::ProxyType<Core::JSONRPC::Message> message(_request->Body< Core::JSONRPC::Message>());
                        Core::ProxyType<Core::JSONRPC::Message> body = Job::Process(_token, message);

                        // If we have no response body, it looks like an async-call...
                        if (body.IsValid() == false) {
                            // It's an a-synchronous call if the id was set but we do not yet have a response.
                            // If the id of the originating message was not set, it is a Notification and no
                            // response is expected at all, just report HTTP NO_CONTENT than
                            if (message->Id.IsSet() == false) {
                                response = IFactories::Instance().Response();
                                response->ErrorCode = Web::STATUS_NO_CONTENT;
                                response->Message = _T("A JSONRPC Notification was send to the server. Processed it..");
                            }
                        }
                        else {
                            response = IFactories::Instance().Response();
                            response->Body(body);
                            // although there is no definitive approved RFC for this consensus is also on failure we should return a status OK (200)
                            // e.g. see here:
                            // https://www.simple-is-better.org/json-rpc/transport_http.html
                            // https://json-rpc.readthedocs.io/en/latest/exceptions.html
                            response->ErrorCode = Web::STATUS_OK;
                            if (body->Error.IsSet() == false) {
                                response->Message = _T("JSONRPC executed succesfully");
                            }
                            else {
#ifdef LEGACY_JSONRPCOVERHTTP_ERRORCODE
                                response->ErrorCode = Web::STATUS_ACCEPTED;
#endif
                                response->Message = _T("Failure on JSONRPC: ") + Core::NumberType<int32_t>(body->Error.Code).Text();
                            }
                        }

                        if (_request->Connection.Value() == Web::Request::CONNECTION_CLOSE) {
                            Job::RequestClose();
                        }
                    }

                    if (response.IsValid() == true) {
                        // Seems we can handle..
                        SetAccessControlOrigin(IsLoopbackConnection(), *_request, *response);

                        if (response->CacheControl.IsSet() == false)
                            response->CacheControl = _T("no-cache, private, no-store, must-revalidate, max-stale=0, post-check=0, pre-check=0");

                        Job::Submit(response);

                        if (_request->Connection.Value() == Web::Request::CONNECTION_CLOSE) {
                            Job::Close();
                        }
                    }

                    // We are done, clear all info
                    _request.Release();

                    Job::Completed();
                }
                string Identifier() const override {
                    string identifier;
                    if (_jsonrpc == false) {
                        identifier = _T("{ \"type\": \"HTTP\",  }");
                    }
                    else {
                        Core::ProxyType<Core::JSONRPC::Message> message(_request->Body<Core::JSONRPC::Message>());

                        identifier = Core::Format(_T("{ \"type\": \"HTTP\", \"id\": %d, \"method\": \"%s\", \"parameters\": %s }"), message->Id.Value(), message->Designator.Value().c_str(), message->Parameters.Value().c_str());
                    }
                    return (identifier);
                }

            private:
                Core::ProxyType<Web::Request> _request;
                string _token;
                bool _jsonrpc;
            };
            class JSONElementJob : public Job {
            public:
                JSONElementJob(JSONElementJob&&) = delete;
                JSONElementJob(const JSONElementJob&) = delete;
                JSONElementJob& operator=(JSONElementJob&&) = delete;
                JSONElementJob& operator=(const JSONElementJob&) = delete;

                JSONElementJob()
                    : Job()
                    , _element()
                    , _jsonrpc(false)
                {
                }
                ~JSONElementJob() override
                {
                    ASSERT(_element.IsValid() == false);
                }

            public:
                Core::ProxyType<Core::JSON::IElement> Set(const uint32_t id, Server* server, Core::ProxyType<Service>& service, Core::ProxyType<Core::JSON::IElement>& element, const string& token, const bool JSONRPC)
                {
                    bool isJSONRPC = JSONRPC;
                    Core::ProxyType<Core::JSON::IElement> response;

                    ASSERT(_element.IsValid() == false);

                    if (isJSONRPC == true) {
                        Core::ProxyType<Web::JSONRPC::Body> message(element);

                        if (message.IsValid() == false) {
                            isJSONRPC = false;
                        }
                        else if (message->Report().IsSet() == true) {
                            // If we also do not have an id, we can not return a suitable JSON message!
                            if (message->Recorded().IsSet() == false) {
                                message->Id.Null(true);
                            }
                            else {
                                message->Id = message->Recorded().Value();
                            }

                            message->Error.SetError(Core::ERROR_PARSE_FAILURE);
                            message->Error.Text = message->Report().Value().Message();
                            response = message;
                        }
                    }

                    if (response.IsValid() == false) {
                        Job::Set(id, server, service);

                        _element = element;
                        _jsonrpc = isJSONRPC;
                        _token = token;
                    }

                    return (response);
                }
                void Dispatch() override
                {
                    ASSERT(Job::HasService() == true);
                    ASSERT(_element.IsValid() == true);

                    if (_jsonrpc == true) {
                        _element = Core::ProxyType<Core::JSON::IElement>(Job::Process(_token, Core::ProxyType<Core::JSONRPC::Message>(_element)));
                    } else {
                        _element = Job::Process(_element);
                    }

                    if (_element.IsValid()) {
                        Job::Submit(_element);
                    }

                    Job::Completed();

                    if (_element.IsValid()) {
                        _element.Release();
                    }
                }
                string Identifier() const override {
                    if (_jsonrpc == true) {
                        Core::ProxyType<Core::JSONRPC::Message> message(_element);
                        if (message.IsValid() == true) {
                            return (Core::Format(_T("{ \"type\": \"WS\", \"id\": %d, \"method\": \"%s\", \"parameters\": %s }"), message->Id.Value(), message->Designator.Value().c_str(), message->Parameters.Value().c_str()));
                        }
                    }
                    string message;
                    _element->ToString(message);
                    return (Core::Format(_T("{ \"type\": \"WS\", \"callsign\": \"%s\", \"message\": %s }"), Callsign().c_str(), message.c_str()));
                }

            private:
                Core::ProxyType<Core::JSON::IElement> _element;
                string _token;
                bool _jsonrpc;
            };
            class TextJob : public Job {
            public:
                TextJob(TextJob&&) = delete;
                TextJob(const TextJob&) = delete;
                TextJob& operator=(TextJob&&) = delete;
                TextJob& operator=(const TextJob&) = delete;

                TextJob() = default;
                ~TextJob() override = default;

            public:
                void Set(const uint32_t id, Server* server, Core::ProxyType<Service>& service, const string& text)
                {
                    Job::Set(id, server, service);
                    _text = text;
                }
                void Dispatch() override
                {
                    ASSERT(HasService() == true);

                    _text = Job::Process(_text);

                    if (_text.empty() == false) {
                        // Fire and forget, We are done !!!
                        Job::Submit(_text);
                        _text.clear();
                    }

                    Job::Completed();
                }
                string Identifier() const override {
                    return(_T("PluginServer::Channel::TextJob::") + Callsign());
                }

            private:
                string _text;
            };
            class JobForwarder {
            public:
                JobForwarder(JobForwarder&&) = delete;
                JobForwarder(const JobForwarder&) = delete;
                JobForwarder& operator=(JobForwarder&&) = delete;
                JobForwarder& operator=(const JobForwarder&) = delete;

                JobForwarder() = default;
                ~JobForwarder() = default;

            public:
                inline void Submit(Core::ProxyType<Job>&& job) {
                    job->GetService().Submit(Core::ProxyType<Core::IDispatch>(job));
                }
            };
            using Jobs = Core::ThrottleQueueType<Core::ProxyType<Job>, JobForwarder>;

        public:
            Channel() = delete;
            Channel(Channel&& copy) = delete;
            Channel(const Channel& copy) = delete;
            Channel& operator=(Channel&&) = delete;
            Channel& operator=(const Channel&) = delete;

            Channel(const SOCKET& connector, const Core::NodeId& remoteId, Core::SocketServerType<Channel>* parent);
            ~Channel() override;

        public:
            inline uint32_t Id() const
            {
                return (PluginHost::Channel::Id());
            }
            static void Initialize(const string& serverPrefix)
            {
                _missingCallsign->ErrorCode = Web::STATUS_BAD_REQUEST;
                _missingCallsign->Message = _T("After the /") + serverPrefix + _T("/ URL a Callsign is expected.");

                _incorrectVersion->ErrorCode = Web::STATUS_BAD_REQUEST;
                _incorrectVersion->Message = _T("Callsign was oke, but the requested version was not supported.");

                _unauthorizedRequest->ErrorCode = Web::STATUS_UNAUTHORIZED;
                _unauthorizedRequest->Message = _T("Request needs authorization, but it was not authorized");
            }
            void Revoke(PluginHost::ISecurity* baseRights)
            {
                PluginHost::Channel::Lock();

                if (_security != baseRights) {
                    if (_security != nullptr) {
                        _security->Release();
                    }
                    _security = baseRights;
                    _security->AddRef();
                }

                PluginHost::Channel::Unlock();
            }
            inline void Submit(const string& text)
            {
                PluginHost::Channel::Submit(text);
            }
            inline void Submit(const Core::ProxyType<Web::Response>& entry)
            {
                PluginHost::Channel::Submit(entry);
            }
            void Submit(const Core::ProxyType<Core::JSON::IElement>& entry)
            {
                if (State() == Channel::ChannelState::WEB) {
                    Core::ProxyType<Web::Response> response = IFactories::Instance().Response();

                    if (response->CacheControl.IsSet() == false)
                        response->CacheControl = _T("no-cache, private, no-store, must-revalidate, max-stale=0, post-check=0, pre-check=0");

                    response->Body(entry);

                    PluginHost::Channel::Submit(response);
                }
                else {
                    PluginHost::Channel::Submit(entry);
                }
            }
            inline void Pop() {
                _jobs.Pop();
            }
            inline void RequestClose() {
                _requestClose = true;
            }

        private:
            bool DesignatorAllowed(const Core::JSONRPC::Message& message, const string& routedCallsign) const
            {
                const string designatorCallsign(Core::JSONRPC::Message::Callsign(message.Designator.Value()));
                return ((routedCallsign == _parent.Services().ControllerCallsign()) || (designatorCallsign.empty() == true) ||
                    (designatorCallsign == routedCallsign));
            }

            bool Allowed(const string& pathParameter, const string& queryParameters)
            {
                Core::URL::KeyValue options(queryParameters);

                Core::TextFragment token = options.Value(_T("token"), false);

                if (token.IsEmpty() == false) {
                    ISecurity* security = _parent.Officer(token.Text());

                    if (security != nullptr) {
                        PluginHost::Channel::Lock();

                        if (_security != nullptr) {
                            _security->Release();
                        }
                        _security = security;
                        _security->AddRef();

                        PluginHost::Channel::Unlock();
                    }
                }

                ASSERT(_security != nullptr);

                return (_security != nullptr ? _security->Allowed(pathParameter) : false);
            }

            // Handle the HTTP Web requests.
            // [INBOUND]  Completed received requests are triggering the Received,
            // [OUTBOUND] Completed send responses are triggering the Send.
            void LinkBody(Core::ProxyType<Request>& request) override
            {
                // This is the time where we determine what body is needed for the incoming request.
                TRACE(WebFlow, (request));

                // Remember the path and options..
                Core::ProxyType<Service> service;
                PluginHost::Request::mode callType;

                uint32_t status = _parent.Services().FromLocator(request->Path, service, callType);

                request->Set(status, Core::ProxyType<PluginHost::Service>(service), callType);

                // for now disable the assert as it is trigger probably when it shouldn't. But we should investigate how to enable it again so it fires at the right time: jira issue METROL-1211 created
                //ASSERT(request->State() != Request::INCOMPLETE);

                if (request->State() == Request::COMPLETE) {

                    ASSERT(service.IsValid() == true);

                    if (callType == PluginHost::Request::mode::RESTFULL) {
                        service->Inbound(*request);
                    } else if (callType == PluginHost::Request::mode::JSONRPC) {
                        request->Body(IFactories::Instance().JSONRPC());
                    }
                }
            }
            void Received(Core::ProxyType<Request>& request) override
            {
                ISecurity* security = nullptr;

                TRACE(WebFlow, (request));

                // See if a token has been hooked up to the request, maybe we need a
                // different security provider.
                if (request->WebToken.IsSet()) {
                    security = _parent.Officer(request->WebToken.Value().Token());

                    // Do we now want this token to be permant for this channel or only
                    // for this request ??? For now we will only use it for this request
                    // If it must be made permanent, swap the current _security with this
                    // one...
                } else if ((request->Verb == Web::Request::HTTP_GET) && (request->Query.IsSet())) {
                    Core::URL::KeyValue options(request->Query.Value());

                    string token = options.Value(_T("token"), false).Text();
                    if (token.empty() == false) {
                        security = _parent.Officer(token);
                    }
                }

                if (security == nullptr) {
                    PluginHost::Channel::Lock();
                    security = _security;
                    security->AddRef();
                    PluginHost::Channel::Unlock();
                }

                // See if we are allowed to process this request..
                if ((security == nullptr) || (security->Allowed(*request) == false)) {
                    request->Unauthorized();
                } else {
                    // If there was no body, we are still incomplete.
                    if (request->State() == Request::INCOMPLETE) {

                        Core::ProxyType<Service> service;
                        PluginHost::Request::mode callType;
                        uint32_t status = _parent.Services().FromLocator(request->Path, service, callType);

                        request->Set(status, Core::ProxyType<PluginHost::Service>(service), callType);
                    } else if ((request->State() == Request::COMPLETE) && (request->HasBody() == true)) {
                        Core::ProxyType<Core::JSONRPC::Message> message(request->Body<Core::JSONRPC::Message>());
                        if (message.IsValid() == true) {
                            ASSERT(request->Service().IsValid() == true);
                            message->ImplicitCallsign(request->Service()->Callsign());

                            const bool designatorAllowed = ((request->RestfulCall() == true) ||
                                (DesignatorAllowed(*message, request->Service()->Callsign()) == true));

                            if (designatorAllowed == false) {
                                SYSLOG(Logging::Error, (_T("Security: JSON-RPC designator '%s' does not match URL service '%s'"),
                                    message->Designator.Value().c_str(), request->Service()->Callsign().c_str()));
                            }

                            if ((designatorAllowed == false) || (security->Allowed(*message) == false)) {
                                request->Unauthorized();
                            }
                        }
                    }
                }

                if (security != nullptr) {
                    // We are done with the security related items, let go of the officer.
                    security->Release();
                }

                switch (request->State()) {
                case Request::OBLIVIOUS: {
                    Core::ProxyType<Web::Response> result(IFactories::Instance().Response());

                    if ((request->Path.empty() == true) || (request->Path == _T("/"))) {
                        result->ErrorCode = Web::STATUS_MOVED_PERMANENTLY;
                        result->Location = _parent.Configuration().Redirect() + _T("?ip=") + _parent.Configuration().Accessor().HostAddress() + _T("&port=") + Core::NumberType<uint16_t>(_parent.Configuration().Accessor().PortNumber()).Text();
                    } else {
                        result->ErrorCode = Web::STATUS_NOT_FOUND;
                        result->Message = "Not Found";
                    }

                    Submit(result);

                    break;
                }
                case Request::MISSING_CALLSIGN: {
                    // Report that we, at least, need a call sign.
                    Submit(_missingCallsign);
                    break;
                }
                case Request::INVALID_VERSION: {
                    // Report that we, at least, need a call sign.
                    Submit(_incorrectVersion);
                    break;
                }
                case Request::UNAUTHORIZED: {
                    // Report that we, at least, need a call sign.
                    Submit(_unauthorizedRequest);
                    break;
                }
                case Request::COMPLETE: {
                    Core::ProxyType<Service> service(request->Service());

                    ASSERT(service.IsValid());

                    Core::ProxyType<Web::Response> response;

                    if (request->RestfulCall() == true) {
                        response = service->Evaluate(*request, Link().RemoteNode().IsLocalInterface());
                    }

                    if (response.IsValid() == true) {
                        // Report that the calls sign could not be found !!
                        Submit(response);
                    } else {
                        // Send the Request object out to be handled.
                        // By definition, we can issue it on a rental thread..
                        Core::ProxyType<WebRequestJob> job(_webJobs.Element());

                        ASSERT(job.IsValid() == true);

                        if (job.IsValid() == true) {
                            Core::ProxyType<Web::Request> baseRequest(request);
                            Core::ProxyType<Web::Response> response = job->Set(Id(), &_parent, service, baseRequest, _security->Token(), !request->RestfulCall());

                            if (response.IsValid() == false) {
                                _jobs.Push(Core::ProxyType<Job>(job));
                            }
                            else {
                                Submit(response);
                            }
                        }
                    }
                    break;
                }
                case Request::INCOMPLETE: {
                    SYSLOG(Logging::Error, (_T("Routing did not complete for request path [%s]"), request->Path.c_str()));

                    Core::ProxyType<Web::Response> response(IFactories::Instance().Response());
                    response->ErrorCode = Web::STATUS_INTERNAL_SERVER_ERROR;
                    response->Message = _T("Request routing did not complete.");

                    Submit(response);
                    break;
                }
                default: {
                    // I think we handled every possible situation
                    ASSERT(false);
                }
                }
            }
            void Send(const Core::ProxyType<Web::Response>& response VARIABLE_IS_NOT_USED) override
            {
                if (_requestClose == true) {
                    PluginHost::Channel::Close(0);
                }
                TRACE(WebFlow, (response));
            }

            // Handle the JSON structs flowing over the WebSocket.
            // [INBOUND]  Completed deserialized JSON objects that are Received, will trigger the Received.
            // [OUTBOUND] Completed serialized JSON objects that are send out, will trigger the Send.
            Core::ProxyType<Core::JSON::IElement> Element(const string& identifier) override
            {
                Core::ProxyType<Core::JSON::IElement> result;

                if (_service.IsValid() == true) {
                    if (State() == JSONRPC) {
                        result = Core::ProxyType<Core::JSON::IElement>(IFactories::Instance().JSONRPC());
                    } else {
                        result = _service->Inbound(identifier);
                    }
                }

                return (result);
            }
            void Send(const Core::ProxyType<Core::JSON::IElement>& element VARIABLE_IS_NOT_USED) override
            {
                TRACE(SocketFlow, (element));
            }
            void Received(Core::ProxyType<Core::JSON::IElement>& element) override
            {
                bool securityClearance = ((State() & Channel::JSONRPC) == 0);

                ASSERT(_service.IsValid() == true);

                TRACE(SocketFlow, (element));

                if (securityClearance == false) {
                    Core::ProxyType<Core::JSONRPC::Message> message(element);
                    if (message.IsValid()) {

                        message->ImplicitCallsign(_service->Callsign());

                        securityClearance = DesignatorAllowed(*message, _service->Callsign());

                        if (securityClearance == true) {
                            PluginHost::Channel::Lock();
                            securityClearance = _security->Allowed(*message);
                            PluginHost::Channel::Unlock();
                        } else {
                            SYSLOG(Logging::Error, (_T("Security: JSON-RPC designator '%s' does not match URL service '%s'"),
                                message->Designator.Value().c_str(), _service->Callsign().c_str()));
                        }

                        if (securityClearance == false) {
                            // Oopsie daisy we are not allowed to handle this request.
                            // TODO: How shall we report back on this?
                            message->Error.SetError(Core::ERROR_PRIVILIGED_REQUEST);
                            Submit(Core::ProxyType<Core::JSON::IElement>(message));
                        }
                    }
                }

                if (securityClearance == true) {
                    // Send the JSON object out to be handled.
                    // By definition, we can issue it on a rental thread..
                    Core::ProxyType<JSONElementJob> job(_jsonJobs.Element());

                    ASSERT(job.IsValid() == true);

                    if ((_service.IsValid() == true) && (job.IsValid() == true)) {
                        Core::ProxyType<Core::JSON::IElement> response = job->Set(Id(), &_parent, _service, element, _security->Token(), ((State() & Channel::JSONRPC) != 0));
                        if (response.IsValid() == false) {
                            _jobs.Push(Core::ProxyType<Job>(job));
                        }
                        else {
                            Submit(response);
                        }
                    }
                }
            }
            void Received(const string& value) override
            {
                ASSERT(_service.IsValid() == true);

                TRACE(TextFlow, (value));

                // Send the JSON object out to be handled.
                // By definition, we can issue it on a rental thread..
                Core::ProxyType<TextJob> job(_textJobs.Element());

                ASSERT(job.IsValid() == true);

                if ((_service.IsValid() == true) && (job.IsValid() == true)) {
                    job->Set(Id(), &_parent, _service, value);
                    _jobs.Push(Core::ProxyType<Job>(job));
                }
            }

            // We are in an upgraded mode, we are a websocket. Time to "deserialize and serialize
            // INBOUND and OUTBOUND information.
            uint16_t SendData(uint8_t* dataFrame, const uint16_t maxSendSize) override
            {
                uint16_t result = 0;

                if (State() == RAW) {
                    result = _service->Outbound(Id(), dataFrame, maxSendSize);
                } else {
                    result = PluginHost::Channel::Serialize(dataFrame, maxSendSize);
                }

                return (result);
            }
            uint16_t ReceiveData(uint8_t* dataFrame, const uint16_t receivedSize) override
            {
                uint16_t result = receivedSize;

                if (State() == RAW) {
                    result = _service->Inbound(Id(), dataFrame, receivedSize);
                } else {
                    result = PluginHost::Channel::Deserialize(dataFrame, receivedSize);
                }

                return (result);
            }

            // Whenever there is  a state change on the link, it is reported here.
            void StateChange() override
            {
                TRACE(Activity, (_T("State change on [%d] to [%s]"), Id(), (IsSuspended() ? _T("SUSPENDED") : (IsUpgrading() ? _T("UPGRADING") : (IsWebSocket() ? _T("WEBSOCKET") : _T("WEBSERVER"))))));

                // If we are closing (or closed) do the clean up
                if (IsOpen() == false) {

                    CleanupService();

                    State(CLOSED, false);

                    _parent.Operational(Id(), false);

                } else if (IsUpgrading() == true) {

                    ASSERT(_service.IsValid() == false);
                    PluginHost::Request::mode callType;
                    // see if we need to subscribe...
                    _parent.Services().FromLocator(Path(), _service, callType);

                    if (_service.IsValid() == false) {
                        AbortUpgrade(Web::STATUS_SERVICE_UNAVAILABLE, _T("Could not find a correct service for this socket."));
                    } else if (Allowed(Path(), Query()) == false) {
                        AbortUpgrade(Web::STATUS_FORBIDDEN, _T("Security prohibites this connection."));
                    } else {
                        bool notification = false;
                        Channel::ChannelState mode = Channel::ChannelState::JSONRPC;

                        const Web::ProtocolsArray& protocols(Protocols());

                        if (protocols.Empty() == true) {
                            // if protocol header is not set sending an empty protocol header is not allowed (at least by chrome)
                            Protocols(Web::ProtocolsArray(protocols));
                        }
                        else for (const auto& protocol : protocols) {
                            if (protocol == _T("notification")) {
                                notification = true;
                            }
                            else if ( (protocol == _T("json")) || (protocol == _T("jsonrpc"))) {
                                mode = Channel::ChannelState::JSON;
                                break;
                            }
                            else if (protocol == _T("text")) {
                                mode = Channel::ChannelState::TEXT;
                            }
                            else if (protocol == _T("raw")) {
                                mode = Channel::ChannelState::RAW;
                            }
                        }

                        if (callType == PluginHost::Request::JSONRPC) {
                            State(static_cast<Channel::ChannelState>(mode), notification);
                            if (_service->Attach(*this) == false) {
                                AbortUpgrade(Web::STATUS_FORBIDDEN, _T("Subscription rejected by the destination plugin."));
                            }
                        }
                        else if (callType == PluginHost::Request::RESTFULL) {
                            State(static_cast<Channel::ChannelState>(mode), notification);
                            if (((IsNotified() == true) && (_service->Subscribe(*this) == false)) || (_service->Attach(*this) == false)) {
                                AbortUpgrade(Web::STATUS_FORBIDDEN, _T("Subscription rejected by the destination plugin."));
                            }
                        }

                    }
                }
                else if ((IsOpen() == true) && (IsWebSocket() == false)) {
                    _parent.Operational(Id(), true);
                }
            }

            friend class Core::SocketServerType<Channel>;

            inline void Id(const uint32_t id)
            {
                SetId(id);
            }

            void CleanupService()
            {
                bool expected = false;
                if (_serviceCleanedUp.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                    if (_service.IsValid() == true) {
                        _service->Unsubscribe(*this);
                        _service->Detach(*this);
                        _service.Release();
                    }
                }
            }

            Server& _parent;
            PluginHost::ISecurity* _security;
            Core::ProxyType<Service> _service;
            bool _requestClose;
            Jobs _jobs;
            std::atomic<bool> _serviceCleanedUp;

            // Factories for creating jobs that can be placed on the PluginHost Worker pool.
            static Core::ProxyPoolType<WebRequestJob> _webJobs;
            static Core::ProxyPoolType<JSONElementJob> _jsonJobs;
            static Core::ProxyPoolType<TextJob> _textJobs;

            // If there is no call sign or the associated handler does not exist,
            // we can return a proper answer, without dispatching.
            static Core::ProxyType<Web::Response> _missingCallsign;

            // If there is a call sign but the version request is not avilable,
            // we can return a proper answer, without dispatching.
            static Core::ProxyType<Web::Response> _incorrectVersion;

            // If a request requires security clearance, but it is not give, for
            // whatever reason, we will report back that the request is unauthorized.
            static Core::ProxyType<Web::Response> _unauthorizedRequest;
        };
        class ChannelMap : public Core::SocketServerType<Channel> {
        private:
            using BaseClass = Core::SocketServerType<Channel>;

        public:
            ChannelMap() = delete;
            ChannelMap(const ChannelMap&) = delete;
            ChannelMap& operator=(const ChannelMap&) = delete;

            PUSH_WARNING(DISABLE_WARNING_THIS_IN_MEMBER_INITIALIZER_LIST)
            ChannelMap(Server& parent, const Core::NodeId& listeningNode)
                : Core::SocketServerType<Channel>(listeningNode)
                , _parent(parent)
                , _connectionCheckTimer(0)
                , _maxRequests(parent.Configuration().ChannelThrottle())
                , _job(*this)
            {
            }
            POP_WARNING()
            ~ChannelMap() = default;

        public:
            uint32_t Open(const uint32_t waitTime, const uint16_t connectionCheckTimer) {
                _connectionCheckTimer = connectionCheckTimer * 1000;
                if (connectionCheckTimer != 0) {
                    _job.Reschedule(Core::Time::Now().Add(_connectionCheckTimer).Ticks());
                }
                return(BaseClass::Open(waitTime));
            }
            uint32_t Close(const uint32_t waitTime) {
                _job.Revoke();

                // Start by closing the server thread..
                // Kill all open connections, we are shutting down !!!
                BaseClass::Close(waitTime);
                BaseClass::Cleanup();

                return (Core::ERROR_NONE);
            }
            void SecurityRevoke(ISecurity* fallback)
            {
                BaseClass::Lock();

                BaseClass::Iterator index(BaseClass::Clients());

                while (index.Next() == true) {
                    index.Client()->Revoke(fallback);
                }

                BaseClass::Unlock();
            }
            inline Server& Parent()
            {
                return (_parent);
            }
            inline uint32_t ActiveClients() const
            {
                return (Core::SocketServerType<Channel>::Count());
            }
            inline Core::ProxyType<Channel> Connection(const uint32_t id) {
                return(BaseClass::Client(id));
            }
            inline uint8_t MaxRequests() const {
                return (_maxRequests);
            }
            void Cleanup() {
                if (_connectionCheckTimer == 0) {
                    _job.Submit();
                }
            }
            void GetMetadata(Core::JSON::ArrayType<Metadata::Channel>& metaData) const;

        private:
            friend class Core::ThreadPool::JobType<ChannelMap&>;

            string JobIdentifier() const {
                return (_T("Thunder::PluginHost::Server::ChannelMap"));
            }

            void Dispatch()
            {
                TRACE(Activity, (string(_T("Cleanup job running..\n"))));

                // Next Clean all Id's from JSONRPC nolonger available
                // 
                // First check and clear, closed connections
                BaseClass::Cleanup();

                if (_connectionCheckTimer != 0) {
                    // Now suspend those that have no activity.
                    BaseClass::Iterator index(BaseClass::Clients());

                    while (index.Next() == true) {
                        if (index.Client()->IsWebSocket() == true){
                            if(index.Client()->HasReadActivity()) {
                                index.Client()->ResetActivity();
                            }
                            else if (index.Client()->IsPingInProgress()) {
                                TRACE(Activity, (_T("Client close without activity on ID [%d]"), index.Client()->Id()));

                                // Oops nothing hapened for a long time, kill the connection
                                // Give it all the time (0) if it i not yet suspended to close. If it is
                                // suspended, force the close down if not closed in 100ms.
                                index.Client()->Close(0);
                            } else {
                                index.Client()->Ping();
                            }
                        } else {
                            if(index.Client()->HasActivity()) {
                                index.Client()->ResetActivity();
                            } else {
                                index.Client()->Close(0);
                            }
                        }
                    }

                    Core::Time NextTick(Core::Time::Now());
                    NextTick.Add(_connectionCheckTimer);

                    _job.Reschedule(NextTick);
                }
            }

        private:
            Server& _parent;
            uint32_t _connectionCheckTimer;
            uint8_t _maxRequests;
            Core::WorkerPool::JobType<ChannelMap&> _job;
        };

    public:
        Server() = delete;
        Server(Server&&) = delete;
        Server(const Server&) = delete;
        Server& operator=(const Server&) = delete;

        Server(Config& configuration, const bool background);
        virtual ~Server();

    public:
        static void PostMortem(Service& service, const IShell::reason why, RPC::IRemoteConnection* connection);

        inline void Statistics(uint32_t& requests, uint32_t& responses, uint32_t& fileBodies, uint32_t& jsonrpc) const {
            _factoriesImplementation.Statistics(requests, responses, fileBodies, jsonrpc);
        }
        inline void SecurityRevoke(PluginHost::ISecurity* security)
        {
            return (_connections.SecurityRevoke(security));
        }
        inline void Cleanup()
        {
            return (_connections.Cleanup());
        }
        inline Core::ProxyType<Server::Channel> Connection(const uint32_t id)
        {
            return (_connections.Connection(id));
        }
        inline void DumpMetadata() {
            const PluginHost::PostMortemDataSink wpSink = _config.PostMortemWorkerPoolSink();
            const PluginHost::PostMortemDataSink csSink = _config.PostMortemCallstackSink();

            if ((wpSink != PluginHost::PostMortemDataSink::DISABLED) || (csSink != PluginHost::PostMortemDataSink::DISABLED)) {

                PostMortemData data;
                _dispatcher.Snapshot(data.WorkerPool);

                Core::JSON::ArrayType<Metadata::Server::Minion>::Iterator index(data.WorkerPool.ThreadPoolRuns.Elements());

                while (index.Next() == true) {

                    const uint64_t threadIdRaw = index.Current().Id.Value();

                    std::list<Core::callstack_info> stackList;
                    if (threadIdRaw != 0) {
                        ::DumpCallStack(PluginHost::Metadata::ThreadId(threadIdRaw), stackList);
                    }

                    if (csSink == PluginHost::PostMortemDataSink::LOG || csSink == PluginHost::PostMortemDataSink::ALL) {
                        for (const Core::callstack_info& entry : stackList) {
                            const char* sym = entry.function.empty() ? "Unknown symbol" : entry.function.c_str();
                            SYSLOG(Logging::Shutdown, (_T("[%s]:[%s]:[%u]:[%p]"),
                                     entry.module.c_str(), sym, static_cast<unsigned int>(entry.line), entry.address));
                        }
                    }

                    PostMortemData::Callstack dump;
                    dump.Id = threadIdRaw;

                    for (const Core::callstack_info& info : stackList) {
                        dump.Data.Add() = CallstackData(info);
                    }

                    data.Callstacks.Add(dump);
                }

                if (csSink == PluginHost::PostMortemDataSink::FILE || csSink == PluginHost::PostMortemDataSink::ALL) {
                    DumpReadableMetadata(data, _config.PostMortemPath());
                }

                // Drop the workerpool info (what is currently running and what is pending) to a file..
                if (wpSink == PluginHost::PostMortemDataSink::FILE || wpSink == PluginHost::PostMortemDataSink::ALL) {
                    Core::File dumpFile(_config.PostMortemPath() + "ThunderInternals.json");
                    if (dumpFile.Create(false) == true) {
                        data.IElement::ToFile(dumpFile);
                    }
                }

                if (wpSink == PluginHost::PostMortemDataSink::LOG || wpSink == PluginHost::PostMortemDataSink::ALL) {
                    string jsonContent;
                    data.IElement::ToString(jsonContent);
                    SYSLOG(Logging::Shutdown, (_T("WorkerPool snapshot start\n")));
                    SYSLOG(Logging::Shutdown, (_T("[%s]\n"), jsonContent.c_str()));
                    SYSLOG(Logging::Shutdown, (_T("WorkerPool snapshot end\n")));
                }
            }
        }
        inline ServiceMap& Services()
        {
            return (_services);
        }
        inline void Metadata(PluginHost::Metadata::Version& data) const
        {
            data.Major = Versioning::Major;
            data.Minor = Versioning::Minor;
            data.Patch = Versioning::Patch;
            data.Hash = string(Core::System::ModuleBuildRef());
        }
        inline void Metadata(Core::JSON::ArrayType<PluginHost::Metadata::Channel>& data) const
        {
            _connections.GetMetadata(data);
            _services.GetMetadata(data);
        }
        inline void Metadata(Core::JSON::ArrayType<PluginHost::Metadata::Service>& data) const {
            _services.GetMetadata(data);
        }
        inline Server::WorkerPoolImplementation& WorkerPool()
        {
            return (_dispatcher);
        }
        inline void Submit(Core::ProxyType<Core::IDispatch>&& job)
        {
            _dispatcher.Submit(std::move(job));
        }
        inline void Schedule(const uint64_t time, const Core::ProxyType<Core::IDispatch>& job)
        {
            _dispatcher.Schedule(time, job);
        }
        inline void Revoke(const Core::ProxyType<Core::IDispatch> job)
        {
            _dispatcher.Revoke(job);
        }
        inline PluginHost::Config& Configuration()
        {
            return (_config);
        }
        inline const PluginHost::Config& Configuration() const
        {
            return (_config);
        }

        void Notification(const string& callsign, const string& jsonrpc_event, const string& message);
        void Open();
        void Close();

        void StateControlStateChange(const string& callsign, const IStateControl::state state);

        uint32_t Persist(const Core::OptionalType<string>& callsign)
        {
            Override infoBlob(_config, _services, Configuration().PersistentPath() + PluginOverrideDirectory);
            return (infoBlob.Save(callsign));
        }

        uint32_t Restore(const Core::OptionalType<string>& callsign)
        {
            Override infoBlob(_config, _services, Configuration().PersistentPath() + PluginOverrideDirectory);
            return (infoBlob.Destroy(callsign));
        }

        void Visit(const std::function<void(const Channel&)>& handler)
        {
            ChannelMap::Iterator it = _connections.Clients();

            while (it.Next() == true) {
                handler(*it.Client());
            }
        }

    private:
        void DumpReadableMetadata(PostMortemData& data, const string& outputPath) const
        {
            string readableDump;

            auto appendLine = [&readableDump](const string& line) {
                readableDump += line;
                readableDump += '\n';
            };

            auto stackForThread = [&data](const Core::instance_id threadId) -> PostMortemData::Callstack* {
                Core::JSON::ArrayType<PostMortemData::Callstack>::Iterator stacks(data.Callstacks.Elements());
                while (stacks.Next() == true) {
                    if (stacks.Current().Id.Value() == threadId) {
                        return (&stacks.Current());
                    }
                }
                return (nullptr);
            };

            auto appendReadableStack = [&appendLine, &stackForThread](const Metadata::Server::Minion& thread) {
                const Core::instance_id threadId = thread.Id.Value();

                appendLine(EMPTY_STRING);
                if (threadId == 0) {
                    appendLine(_T("Thread <unavailable>"));
                }
                else {
                    appendLine(Core::Format(_T("Thread 0x%llx"), static_cast<unsigned long long>(threadId)));
                }
                appendLine(Core::Format(_T("  job: %s"), ((thread.Job.IsSet() == true) && (thread.Job.Value().empty() == false)) ? thread.Job.Value().c_str() : _T("<none>")));
                appendLine(Core::Format(_T("  runs: %u"), thread.Runs.Value()));
                appendLine(EMPTY_STRING);

                if (threadId == 0) {
                    appendLine(_T("  <no thread id available; stack not captured>"));
                    return;
                }

                PostMortemData::Callstack* stack = stackForThread(threadId);
                if ((stack == nullptr) || (stack->Data.Length() == 0)) {
                    appendLine(_T("  <no stack available>"));
                    return;
                }

                uint32_t counter = 0;
                Core::JSON::ArrayType<CallstackData>::Iterator entries(stack->Data.Elements());
                while (entries.Next() == true) {
                    const CallstackData& entry = entries.Current();
                    if (entry.Line.IsSet() == true) {
                        appendLine(Core::Format(_T("  #%02u [0x%llx] %s %s [%u]"), counter, static_cast<unsigned long long>(entry.Address.Value()), entry.Module.Value().c_str(), entry.Function.Value().c_str(), entry.Line.Value()));
                    }
                    else {
                        appendLine(Core::Format(_T("  #%02u [0x%llx] %s %s"), counter, static_cast<unsigned long long>(entry.Address.Value()), entry.Module.Value().c_str(), entry.Function.Value().c_str()));
                    }
                    ++counter;
                }
            };

            appendLine(_T("Thunder Worker Pool Post-Mortem"));
            appendLine(EMPTY_STRING);

            appendLine(_T("Pending requests:"));
            if (data.WorkerPool.PendingRequests.Length() == 0) {
                appendLine(_T("  <none>"));
            }
            else {
                Core::JSON::ArrayType<Core::JSON::String>::Iterator pending(data.WorkerPool.PendingRequests.Elements());
                while (pending.Next() == true) {
                    appendLine(Core::Format(_T("  %s"), pending.Current().Value().c_str()));
                }
            }

            Core::JSON::ArrayType<Metadata::Server::Minion>::Iterator index(data.WorkerPool.ThreadPoolRuns.Elements());
            while (index.Next() == true) {
                appendReadableStack(index.Current());
            }

            Core::File readableDumpFile(outputPath + "ThunderInternals.txt");
            if (readableDumpFile.Create(false) == true) {
                const uint32_t dumpSize = static_cast<uint32_t>(readableDump.length() * sizeof(string::value_type));
                const uint32_t written = readableDumpFile.Write(reinterpret_cast<const uint8_t*>(readableDump.c_str()), dumpSize);
                if (written != dumpSize) {
                    SYSLOG(Logging::Error, (_T("Could not write complete postmortem dump [%s]."), readableDumpFile.Name().c_str()));
                }
            }
            else {
                SYSLOG(Logging::Error, (_T("Could not create postmortem dump [%s]."), readableDumpFile.Name().c_str()));
            }
        }

        void Operational(const uint32_t id, const bool upAndRunning)
        {
            if (upAndRunning == true) {
                Services().Opened(id);
            }
            else {
                Services().Closed(id);
            }
        }

    private:
        Core::ProxyType<Service> Controller()
        {
            return (_controller);
        }
        ISecurity* Officer(const string& token)
        {
            return (_services.Officer(token));
        }
        ISecurity* Officer()
        {
            return (_config.Security());
        }

    private:
        static bool IsLoopbackOrigin(const string& origin);
        static void SetAccessControlOrigin(const bool isLoopbackConnection, const Web::Request& request, Web::Response& response);
        void InsertLoadPluginConfig(Core::JSON::ArrayType<Plugin::Config>::Iterator index, Plugin::Config& metaDataConfig, const bool thunderextension, const bool background);

    private:
        Core::NodeId _accessor;

        // Here we start dispatching to different threads for different requests if required and if we have a service
        // that can handle the request.
        WorkerPoolImplementation _dispatcher;

        // Remember the interesting and properly formatted part of the configuration.
        PluginHost::Config& _config;

        // Create the server. This is a socket listening for incoming connections. Any connection comming in, will be
        // linked to this server and will forward the received requests to this server. This server will than handl it using a thread pool.
        ChannelMap _connections;

        // Maintain a list of all the loaded plugin servers. Here we can dispatch work to.
        ServiceMap _services;

        PluginHost::InputHandler _inputHandler;

        // Hold on to the controller that controls the PluginHost. Using this plugin, the
        // system can externally control the webbridge.
        Core::ProxyType<Service> _controller;

        // All the object required for regular communication are coming from proxypools, which
        // will be parts of this server.
        FactoriesImplementation _factoriesImplementation;
    };
}
}

#endif // __WEBPLUGINSERVER_H

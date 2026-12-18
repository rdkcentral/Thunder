/*
 * If not stated otherwise in this file or this component's LICENSE file the
 * following copyright and licenses apply:
 *
 * Copyright 2022 Metrological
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

#pragma once

#include "Module.h"
#include "MessageDispatcher.h"
#include "TraceFactory.h"
#include "DirectOutput.h"

#ifdef MESSAGING_EXTERNAL_OUTPUT
    #include <map>
    #include <tuple>
#endif

namespace Thunder {

    namespace Messaging {

        template <const Core::Messaging::Metadata::type TYPE>
        using BaseCategoryType = Core::Messaging::BaseCategoryType<TYPE>;

        using TextMessage = Core::Messaging::TextMessage;

        /**
        * @brief Class responsible for:
        *        - opening buffers
        *        - reading configuration and setting message configuration accordingly
        *        - a center, where messages (and its information) from specific componenets can be pushed
        *        - receiving information that specific message should be enabled or disabled
        */
        class EXTERNAL MessageUnit : public Core::Messaging::IStore {
        public:
            static constexpr uint16_t MaxMetadataBufferSize = 16 * 1024;
            static constexpr uint16_t MaxMetadataSize = 256;
            static constexpr uint16_t MaxDataBufferSize = 63 * 1024;
            static constexpr uint16_t MaxMessageSize = 32 * 1024;

            static constexpr uint16_t DefaultMetadataBufferSize = (MaxMetadataBufferSize / 4);
            static constexpr uint16_t DefaultMetadataSize = (MaxMetadataSize / 4);
            static constexpr uint16_t DefaultDataBufferSize = (MaxDataBufferSize / 4);
            static constexpr uint16_t DefaultMessageSize = (MaxMessageSize / 4);

            static constexpr uint16_t MinMetadataBufferSize = (DefaultMetadataBufferSize / 4);
            static constexpr uint16_t MinMetadataSize = (DefaultMetadataSize / 4);
            static constexpr uint16_t MinDataBufferSize = (DefaultDataBufferSize / 4);
            static constexpr uint16_t MinMessageSize = (DefaultMessageSize / 4);

            enum metadataFrameProtocol : uint8_t {
                UPDATE      = 0,
                CONTROLS    = 1,
                MODULES     = 2
            };

            enum flush : uint8_t {
                OFF                = 0,
                FLUSH              = 1,
                FLUSH_ABBREVIATED  = 2
            };

            using OutputMode = Core::Messaging::OutputMode;

            using OutputTargets = Core::Messaging::OutputTargets;

            class EXTERNAL Buffer : public Core::IPC::BufferType<static_cast<uint16_t>(~0)> {
            public:
                Buffer()
                    : Core::IPC::BufferType<static_cast<uint16_t>(~0)>(MessageUnit::Instance()._settings.MetadataBufferSize())
                {
                    ASSERT(MessageUnit::Instance()._settings.MetadataBufferSize() != 0);
                }
                ~Buffer() = default;

                Buffer(const Buffer&) = delete;
                Buffer& operator=(const Buffer&) = delete;
            };

            using MetadataFrame = Core::IPCMessageType<1, Buffer, Buffer>;

            /**
             * @brief Class responsible for maintaining the state of a specific Message module/category known to
             *        the system..
             */
            class EXTERNAL Control : public Core::Messaging::Metadata {
            public:
                Control& operator=(const Control& copy) = delete;

                Control()
                    : Core::Messaging::Metadata()
                    , _enabled()
                    , _routing()
                {
                }
                // Construct with metadata and optional enabled/routing overrides.
                explicit Control(const Metadata& info,
                                 const Core::OptionalType<bool> enabled = {},
                                 const Core::OptionalType<Core::Messaging::OutputMode> routing = {})
                    : Core::Messaging::Metadata(info)
                    , _enabled(enabled)
                    , _routing(routing)
                {
                }
                Control(Control&& rhs) noexcept
                    : Core::Messaging::Metadata(std::move(rhs))
                    , _enabled(std::move(rhs._enabled))
                    , _routing(std::move(rhs._routing))
                {
                }
                Control(const Control& copy)
                    : Core::Messaging::Metadata(copy)
                    , _enabled(copy._enabled)
                    , _routing(copy._routing)
                {
                }
                ~Control() = default;

                Control& operator=(Control&& move) noexcept
                {
                    if (this != &move) {
                        Core::Messaging::Metadata::operator=(std::move(move));
                        _enabled = std::move(move._enabled);
                        _routing = std::move(move._routing);
                    }
                    return (*this);
                }

            public:
                const Core::OptionalType<bool>& Enabled() const {
                    return (_enabled);
                }

                const Core::OptionalType<Core::Messaging::OutputMode>& Routing() const {
                    return (_routing);
                }

                void SetEnabled(const bool enabled) {
                    _enabled = enabled;
                }

                void SetRouting(const Core::Messaging::OutputMode routing) {
                    _routing = routing;
                }
                
                uint16_t Serialize(uint8_t buffer[], const uint16_t bufferSize) const
                {
                    uint16_t length = Metadata::Serialize(buffer, bufferSize);

                    if ((length == 0) || (length >= bufferSize)) {
                        TRACE_L1("Could not serialize control !!!");
                        length = 0;
                    }
                    else {
                        buffer[length++] = (_enabled.IsSet() && _enabled.Value()) ? 1 : 0;
                    }

                    return (length);
                }
                
                uint16_t Deserialize(const uint8_t buffer[], const uint16_t bufferSize)
                {
                    uint16_t length = Metadata::Deserialize(buffer, bufferSize);

                    if ((length == 0) || (length >= bufferSize)) {
                        TRACE_L1("Could not deserialize control !!!");
                        length = 0;
                    }
                    else {
                        _enabled = (buffer[length++] != 0);
                    }

                    return (length);
                }

            private:
                Core::OptionalType<bool> _enabled;
                Core::OptionalType<Core::Messaging::OutputMode> _routing;
            };

            using ControlList = std::vector<Control>;
            class EXTERNAL Iterator {
            public:
                Iterator(const Iterator&) = delete;
                Iterator& operator=(const Iterator&) = delete;

                Iterator()
                    : _position(0)
                    , _container()
                    , _index()
                {
                }
                Iterator(const ControlList& copy)
                    : _position(0)
                    , _container(copy)
                    , _index(_container.begin())
                {
                }
                Iterator(Iterator&& move) noexcept
                    : _position(0)
                    , _container(std::move(move._container))
                    , _index(_container.begin())
                {
                    move._position = 0;
                    move._container.clear();
                    move._index = move._container.begin();
                }
                ~Iterator() = default;

                Iterator& operator=(Iterator&& move) noexcept
                {
                    if (this != &move) {
                        _position = 0;
                        _container = std::move(move._container);
                        _index = _container.begin();

                        move._position = 0;
                        move._container.clear();
                        move._index = move._container.begin();
                    }

                    return (*this);
                }
                Iterator& operator=(ControlList&& rhs) noexcept
                {
                    _position = 0;
                    _container = std::move(rhs);
                    _index = _container.begin();

                    return (*this);
                }

            public:
                bool IsValid() const {
                    return ((_position > 0) && (_index != _container.end()));
                }

                void Reset()
                {
                    _position = 0;
                    _index = _container.begin();
                }

                bool Next()
                {
                    if (_position == 0) {
                        _position++;
                    }
                    else if (_index != _container.end()) {
                        _position++;
                        _index++;
                    }

                    return (_index != _container.end());
                }

                Core::Messaging::Metadata::type Type() const
                {
                    ASSERT(IsValid());

                    return (_index->Type());
                }

                const string& Module() const
                {
                    ASSERT(IsValid());

                    return (_index->Module());
                }

                const string& Category() const
                {
                    ASSERT(IsValid());

                    return (_index->Category());
                }

                bool Enabled() const
                {
                    ASSERT(IsValid());
                    
                    return (_index->Enabled().Value());
                }

            private:
                uint32_t _position;
                ControlList _container;
                ControlList::iterator _index;
            };

            class EXTERNAL Settings {
            private:
                static constexpr const TCHAR* MESSAGE_DISPATCHER_CONFIG_ENV = _T("MESSAGE_DISPATCHER_CONFIG");
                static constexpr const TCHAR  DELIMITER = '|';

                enum mode : uint8_t {
                    BACKGROUND     = 0x01,
                    DIRECT         = 0x02,
                    ABBREVIATED    = 0x04,
                    REDIRECT_OUT   = 0x08,
                    REDIRECT_ERROR = 0x10,
                    NO_TIME        = 0x20
                };

            public:
                /**
                 * @brief JSON Settings for all messages
                 */
                class EXTERNAL Config : public Core::JSON::Container {
                public:
                    class DirectSettings : public Core::JSON::Container {
                    public:
                        DirectSettings()
                            : Core::JSON::Container()
                            , Abbreviated(false)
                            , Time(true)
                        {
                            Add(_T("abbreviated"), &Abbreviated);
                            Add(_T("time"), &Time);
                        }

                        Core::JSON::Boolean Abbreviated;
                        Core::JSON::Boolean Time;
                    };

                    class Section : public Core::JSON::Container {
                    public:
                        class Entry : public Core::JSON::Container {
                        public:
                            Entry()
                                : Core::JSON::Container()
                                , Module()
                                , Category()
                                , Enabled(false)
                                , Output(Core::Messaging::OutputMode::HANDLER)
                            {
                                Add(_T("module"), &Module);
                                Add(_T("category"), &Category);
                                Add(_T("enabled"), &Enabled);
                                Add(_T("output"), &Output);
                            }
                            Entry(const string& module, const string& category, const bool enabled)
                                : Entry()
                            {
                                Module = module;
                                Category = category;
                                Enabled = enabled;
                            }
                            Entry(Entry&& other) noexcept
                                : Core::JSON::Container()
                                , Module(std::move(other.Module))
                                , Category(std::move(other.Category))
                                , Enabled(std::move(other.Enabled))
                                , Output(std::move(other.Output))
                            {
                                Add(_T("module"), &Module);
                                Add(_T("category"), &Category);
                                Add(_T("enabled"), &Enabled);
                                Add(_T("output"), &Output);
                            }
                            Entry(const Entry& other)
                                : Core::JSON::Container()
                                , Module(other.Module)
                                , Category(other.Category)
                                , Enabled(other.Enabled)
                                , Output(other.Output)
                            {
                                Add(_T("module"), &Module);
                                Add(_T("category"), &Category);
                                Add(_T("enabled"), &Enabled);
                                Add(_T("output"), &Output);
                            }

                            Entry& operator=(Entry&& other) noexcept
                            {
                                if (&other != this) {
                                    Module = std::move(other.Module);
                                    Category = std::move(other.Category);
                                    Enabled = std::move(other.Enabled);
                                    Output = std::move(other.Output);
                                }
                                
                                return (*this);
                            }
 
                            Entry& operator=(const Entry& other)
                            {
                                if (&other != this) {
                                    Module = other.Module;
                                    Category = other.Category;
                                    Enabled = other.Enabled;
                                    Output = other.Output;
                                }
                                
                                return (*this);
                            }
                            ~Entry() = default;

                        public:
                            Core::JSON::String Module;
                            Core::JSON::String Category;
                            Core::JSON::Boolean Enabled;
                            Core::JSON::EnumType<MessageUnit::OutputMode> Output;
                        };

                    public:
                        Section(Section&& other) = delete;
                        Section(const Section& other) = delete;
                        Section& operator=(Section&& other) = delete;
                        Section& operator=(const Section& other) = delete;

                        Section()
                            : Core::JSON::Container()
                            , Settings()
                            , Output(Core::Messaging::OutputMode::HANDLER) {
                            Add(_T("settings"), &Settings);
                            Add(_T("output"), &Output);
                        }
                        ~Section() = default;

                    public:
                        Core::JSON::ArrayType<Entry> Settings;
                        Core::JSON::EnumType<MessageUnit::OutputMode> Output;
                    };

                public:
                    Config()
                        : Core::JSON::Container()
                        , Tracing()
                        , Logging()
                        , Reporting()
                        , Assertion()
                        , Telemetry()
                        , Output(Core::Messaging::OutputMode::HANDLER)
                        , Port(0)
                        , Path(_T("MessageDispatcher"))
                        , Out(true)
                        , Error(true)
                        , DataSize(MessageUnit::DefaultDataBufferSize)
                        , MetadataBufferSize(MessageUnit::DefaultMetadataBufferSize)
                        , MetadataSize(MessageUnit::DefaultMetadataSize)
                        , MessageSize(MessageUnit::DefaultMessageSize)
                    {
                        Add(_T("tracing"), &Tracing);
                        Add(_T("logging"), &Logging);
                        Add(_T("reporting"), &Reporting);
                        Add(_T("assertion"), &Assertion);
                        Add(_T("telemetry"), &Telemetry);
                        Add(_T("direct"), &Direct);
                        Add(_T("output"), &Output);
                        Add(_T("path"), &Path);
                        Add(_T("port"), &Port);
                        Add(_T("stdout"), &Out);
                        Add(_T("stderr"), &Error);
                        Add(_T("datasize"), &DataSize);
                        Add(_T("metadatabuffersize"), &MetadataBufferSize);
                        Add(_T("metadatasize"), &MetadataSize);
                        Add(_T("messagesize"), &MessageSize);
                    }
                    ~Config() = default;
                    Config(const Config& other) = delete;
                    Config& operator=(const Config& other) = delete;

                public:
                    Section Tracing;
                    Section Logging;
                    Section Reporting;
                    Section Assertion;
                    Section Telemetry;
                    DirectSettings Direct;
                    Core::JSON::EnumType<MessageUnit::OutputMode> Output;
                    Core::JSON::DecUInt16 Port;
                    Core::JSON::String Path;
                    Core::JSON::Boolean Out;
                    Core::JSON::Boolean Error;
                    Core::JSON::DecUInt16 DataSize;
                    Core::JSON::DecUInt16 MetadataBufferSize;
                    Core::JSON::DecUInt16 MetadataSize;
                    Core::JSON::DecUInt16 MessageSize;
                };

            public:
                Settings(const Settings&) = delete;
                Settings& operator=(const Settings&) = delete;

                Settings()
                    : _adminLock()
                    , _settings()
                    , _path()
                    , _identifier()
                    , _socketPort()
                    , _permission(0)
                    , _mode(static_cast<mode>(0))
                    , _dataSize()
                    , _metadataBufferSize()
                    , _metadataSize()
                    , _messageSize()
                {
                }
                ~Settings() = default;

            public:
                const string& BasePath() const {
                    return(_path);
                }

                const string& Identifier() const {
                    return (_identifier);
                }

                uint16_t SocketPort() const {
                    return (_socketPort);
                }

                uint16_t DataSize() const {
                    return (_dataSize);
                }

                uint16_t Permission() const {
                    return (_permission);
                }

                uint16_t MetadataBufferSize() const {
                    return (_metadataBufferSize);
                }

                uint16_t MetadataSize() const {
                    return (_metadataSize);
                }

                uint16_t MessageSize() const {
                    return (_messageSize);
                }

                bool IsBackground() const {
                    return ((_mode & mode::BACKGROUND) != 0);
                }

                bool IsDirect() const {
                    return ((_mode & mode::DIRECT) != 0);
                }

                bool IsTimeEnabled() const {
                    return ((_mode & mode::NO_TIME) == 0);
                }

                bool HasRedirectedOut() const {
                    return ((_mode & mode::REDIRECT_OUT) != 0);
                }

                bool HasRedirectedError() const {
                    return ((_mode & mode::REDIRECT_ERROR) != 0);
                }

                Core::Messaging::MessageInfo::abbreviate IsAbbreviated() const {
                    Core::Messaging::MessageInfo::abbreviate abbreviate;

                    if ((_mode & mode::ABBREVIATED) == 0) {
                        abbreviate = Core::Messaging::MessageInfo::abbreviate::FULL;
                    }
                    else {
                        abbreviate = Core::Messaging::MessageInfo::abbreviate::ABBREVIATED;
                    }

                    return (abbreviate);
                }

                void Configure(const string& basePath, const string& identifier, const Config& jsonParsed, const bool background, const flush flushMode)
                {
                    _settings.clear();
                    string messagingFolder;
                    Core::ParsePathInfo(jsonParsed.Path.Value(), messagingFolder, _permission);

                    _path = Core::Directory::Normalize(basePath) + messagingFolder;
                    _identifier = identifier;
                    _socketPort = jsonParsed.Port.Value();
                    _mode = (background ? mode::BACKGROUND : 0) | 
                            (((flushMode != flush::OFF) || (jsonParsed.Output.IsSet() && (jsonParsed.Output.Value() != Core::Messaging::OutputMode::HANDLER))) ? mode::DIRECT : 0) |
                            (((flushMode == flush::FLUSH_ABBREVIATED) || jsonParsed.Direct.Abbreviated.Value()) ? mode::ABBREVIATED : 0) |
                            ((jsonParsed.Direct.Time.Value() == false) ? mode::NO_TIME : 0) |
                            (jsonParsed.Error.Value() ? mode::REDIRECT_ERROR : 0) |
                            (jsonParsed.Out.IsSet() ? (jsonParsed.Out.Value() ? mode::REDIRECT_OUT : 0) : (background ? mode::REDIRECT_OUT : 0));

                    _metadataBufferSize = jsonParsed.MetadataBufferSize.Value();
                    if (_metadataBufferSize > MessageUnit::MaxMetadataBufferSize) {
                        TRACE_L1("MetadataBufferSize (%u) exceeds maximum (%u)! Using maximum instead.", _metadataBufferSize, MessageUnit::MaxMetadataBufferSize);
                        _metadataBufferSize = MessageUnit::MaxMetadataBufferSize;
                        ASSERT(false);
                    }
                    else if (_metadataBufferSize < MessageUnit::MinMetadataBufferSize) {
                        TRACE_L1("MetadataBufferSize (%u) is below minimum (%u)! Using minimum instead.", _metadataBufferSize, MessageUnit::MinMetadataBufferSize);
                        _metadataBufferSize = MessageUnit::MinMetadataBufferSize;
                        ASSERT(false);
                    }

                    _metadataSize = jsonParsed.MetadataSize.Value();
                    if (_metadataSize > MessageUnit::MaxMetadataSize) {
                        TRACE_L1("MetadataSize (%u) exceeds maximum (%u)! Using maximum instead.", _metadataSize, MessageUnit::MaxMetadataSize);
                        _metadataSize = MessageUnit::MaxMetadataSize;
                        ASSERT(false);
                    }
                    else if (_metadataSize < MessageUnit::MinMetadataSize) {
                        TRACE_L1("MetadataSize (%u) is below minimum (%u)! Using minimum instead.", _metadataSize, MessageUnit::MinMetadataSize);
                        _metadataSize = MessageUnit::MinMetadataSize;
                        ASSERT(false);
                    }

                    _messageSize = jsonParsed.MessageSize.Value();
                    if (_messageSize > MessageUnit::MaxMessageSize) {
                        TRACE_L1("MessageSize (%u) exceeds maximum (%u)! Using maximum instead.", _messageSize, MessageUnit::MaxMessageSize);
                        _messageSize = MessageUnit::MaxMessageSize;
                        ASSERT(false);
                    }
                    else if (_messageSize < MessageUnit::MinMessageSize) {
                        TRACE_L1("MessageSize (%u) is below minimum (%u)! Using minimum instead.", _messageSize, MessageUnit::MinMessageSize);
                        _messageSize = MessageUnit::MinMessageSize;
                        ASSERT(false);
                    }

                    // Populate _settings (with routing) first so HasPluginOutput() can be used below.
                    FromConfig(jsonParsed);

                    // In DirectOutput mode (-f), skip creating the data buffer UNLESS specific
                    // entries explicitly request plugin or both output.
                    if ((IsDirect() == true) && (HasPluginOutput() == false)) {
                        _dataSize = 0;
                    }
                    else {
                        _dataSize = jsonParsed.DataSize.Value();
                        if (_dataSize > MessageUnit::MaxDataBufferSize) {
                            TRACE_L1("DataSize (%u) exceeds maximum (%u)! Using maximum instead.", _dataSize, MessageUnit::MaxDataBufferSize);
                            _dataSize = MessageUnit::MaxDataBufferSize;
                            ASSERT(false);
                        }
                        else if (_dataSize < MessageUnit::MinDataBufferSize) {
                            TRACE_L1("DataSize (%u) is below minimum (%u)! Using minimum instead.", _dataSize, MessageUnit::MinDataBufferSize);
                            _dataSize = MessageUnit::MinDataBufferSize;
                            ASSERT(false);
                        }
                    }
                }

                /**
                 * @brief Based on new metadata, update a specific setting. If there is no match, add entry to the list
                 */
                void Update(const Core::Messaging::Metadata& metaData, const bool isEnabled)
                {
                    bool enabled = metaData.Default();
                    Core::OptionalType<Core::Messaging::OutputMode> routing;

                    TRACE_L1("Updating settings(s): '%s':'%s'->%u\n", metaData.Category().c_str(), metaData.Module().c_str(), isEnabled);

                    _adminLock.Lock();

                    ControlList::iterator index = _settings.begin();

                    // First see if we have an exact match..
                    while ((index != _settings.end()) && (*index != metaData)) {
                        if (index->Applicable(metaData) == true) {
                            if (index->Enabled().IsSet() == true) {
                                enabled = index->Enabled().Value();
                            }
                        }
                        index++;
                    }

                    if (index != _settings.end()) {
                        if (index->Routing().IsSet() == true) {
                            routing = index->Routing().Value();
                        }
                        index = _settings.erase(index);

                        while (index != _settings.end()) {
                            if (index->Applicable(metaData) == true) {
                                if (index->Enabled().IsSet() == true) {
                                    enabled = index->Enabled().Value();
                                }
                            }
                            index++;
                        }
                    }

                    if ((enabled != isEnabled) || (routing.IsSet() == true)) {
                        _settings.emplace_back(metaData, isEnabled, routing);
                    }

                    _adminLock.Unlock();
                }

                /**
                 * @brief Check if specific based on current settings a control should be enabled
                 */
                bool IsEnabled(const Core::Messaging::Metadata& metaData) const
                {
                    bool done = false;
                    bool result = metaData.Default();

                    _adminLock.Lock();

                    ControlList::const_iterator index = _settings.cbegin();

                    // First see if we have an exact match..
                    while ((done == false) && (index != _settings.end())) {
                        if (*index == metaData) {
                            done = true;

                            if (index->Enabled().IsSet() == true) {
                                result = index->Enabled().Value();
                            }
                        }
                        else if (index->Applicable(metaData) == true) {
                            if (index->Enabled().IsSet() == true) {
                                result = index->Enabled().Value();
                            }
                            index++;
                        }
                        else {
                            index++;
                        }
                    }

                    _adminLock.Unlock();

                    return (result);
                }

                // Returns whether any entry in _settings requires the data buffer (plugin or both).
                // Used to decide whether the buffer should be created in DirectOutput mode.
                bool HasPluginOutput() const
                {
                    bool found = false;

                    _adminLock.Lock();

                    for (const auto& entry : _settings) {
                        if (entry.Routing().IsSet() == true) {
                            const OutputMode mode = entry.Routing().Value();

                            if ((mode == Core::Messaging::OutputMode::HANDLER) || (mode == Core::Messaging::OutputMode::ALL)) {
                                found = true;
                                break;
                            }
                        }
                    }

                    _adminLock.Unlock();

                    return (found);
                }

                // Resolves the effective OutputMode for a given message. Walks _settings with
                // the same Applicable()/exact-match scan used by IsEnabled(), only considering
                // entries that carry a routing override (HasRouting() == true).
                OutputMode EffectiveOutput(const Core::Messaging::Metadata& metaData) const
                {
                    bool done = false;
                    OutputMode result = IsDirect() ? Core::Messaging::OutputMode::DIRECT : Core::Messaging::OutputMode::HANDLER;

                    _adminLock.Lock();

                    ControlList::const_iterator index = _settings.cbegin();

                    while ((done == false) && (index != _settings.end())) {
                        if (*index == metaData) {
                            done = true;

                            if (index->Routing().IsSet() == true) {
                                result = index->Routing().Value();
                            }
                        }
                        else if (index->Applicable(metaData) == true) {

                            if (index->Routing().IsSet() == true) {
                                result = index->Routing().Value();
                            }
                            index++;
                        }
                        else {
                            index++;
                        }
                    }

                    _adminLock.Unlock();

                    return (result);
                }
                void Save() const
                {
                    // Store all config info..
                    string settings = _path + DELIMITER +
                               _identifier + DELIMITER +
                               Core::NumberType<uint16_t>(_socketPort).Text() + DELIMITER +
                               Core::NumberType<uint8_t>(_mode & (mode::BACKGROUND|mode::DIRECT|mode::ABBREVIATED|mode::NO_TIME)).Text() + DELIMITER +
                               Core::NumberType<uint16_t>(_dataSize).Text() + DELIMITER +
                               Core::NumberType<uint16_t>(_metadataBufferSize).Text() + DELIMITER +
                               Core::NumberType<uint16_t>(_metadataSize).Text() + DELIMITER +
                               Core::NumberType<uint16_t>(_messageSize).Text();

                    // type|module|category|hasEnabled|enabled|hasRouting|routeMode
                    for (auto& entry : _settings) {
                        settings += DELIMITER + Core::NumberType<uint8_t>(entry.Type()).Text() +
                                    DELIMITER + entry.Module() +
                                    DELIMITER + entry.Category() +
                                    DELIMITER + (entry.Enabled().IsSet()  ? '1' : '0') +
                                    DELIMITER + (entry.Enabled().Value()  ? '1' : '0') +
                                    DELIMITER + (entry.Routing().IsSet()  ? '1' : '0') +
                                    DELIMITER + Core::NumberType<uint8_t>(static_cast<uint8_t>(entry.Routing().Value())).Text();
                    }

                    Core::SystemInfo::SetEnvironment(MESSAGE_DISPATCHER_CONFIG_ENV, settings, true);
                }

                void Load()
                {
                    string settings;
                    Core::SystemInfo::GetEnvironment(MESSAGE_DISPATCHER_CONFIG_ENV, settings);
                    Core::TextSegmentIterator iterator(Core::TextFragment(settings, 0, static_cast<uint16_t>(settings.length())), false, DELIMITER);

                    _path.clear();
                    _identifier.clear();
                    _socketPort = 0;
                    _mode = 0;
                    _dataSize = 0;
                    _metadataBufferSize = 0;
                    _metadataSize = 0;
                    _messageSize = 0;
                    _settings.clear();

                    if (iterator.Next() == true) {
                        _path = iterator.Current().Text();
                        if (iterator.Next() == true) {
                            _identifier = iterator.Current().Text();
                            if (iterator.Next() == true) {
                                _socketPort = Core::NumberType<uint16_t>(iterator.Current()).Value();
                                if (iterator.Next() == true) {
                                    _mode = Core::NumberType<uint8_t>(iterator.Current()).Value();
                                    if (iterator.Next() == true) {
                                        _dataSize = Core::NumberType<uint16_t>(iterator.Current()).Value();
                                        if (iterator.Next() == true) {
                                            _metadataBufferSize = Core::NumberType<uint16_t>(iterator.Current()).Value();
                                            if (iterator.Next() == true) {
                                                _metadataSize = Core::NumberType<uint16_t>(iterator.Current()).Value();
                                                if (iterator.Next() == true) {
                                                    _messageSize = Core::NumberType<uint16_t>(iterator.Current()).Value();
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // type|module|category|hasEnabled|enabled|hasRouting|routeMode
                    while (iterator.Next()) {
                        uint8_t type = Core::NumberType<uint8_t>(iterator.Current()).Value();
                        if (iterator.Next() == true) {
                            string module = iterator.Current().Text();
                            if (iterator.Next() == true) {
                                string category = iterator.Current().Text();
                                if (iterator.Next() == true) {
                                    const uint8_t hasEnabled = Core::NumberType<uint8_t>(iterator.Current()).Value();
                                    if (iterator.Next() == true) {
                                        const uint8_t enabled = Core::NumberType<uint8_t>(iterator.Current()).Value();
                                        if (iterator.Next() == true) {
                                            const uint8_t hasRouting = Core::NumberType<uint8_t>(iterator.Current()).Value();
                                            if (iterator.Next() == true) {
                                                const uint8_t routeMode = Core::NumberType<uint8_t>(iterator.Current()).Value();
                                                if ((type >= Core::Messaging::Metadata::type::TRACING) && (type <= Core::Messaging::Metadata::type::TELEMETRY)) {
                                                    Core::Messaging::Metadata info(static_cast<Core::Messaging::Metadata::type>(type), category, module);
                                                    const bool hasE = (hasEnabled != 0);
                                                    const bool hasR = (hasRouting != 0) && (routeMode <= static_cast<uint8_t>(Core::Messaging::OutputMode::EXTERNAL_DIRECT));
                                                    if ((hasE == true) && (hasR == true)) {
                                                        _settings.emplace_back(info, (enabled != 0), static_cast<OutputMode>(routeMode));
                                                    } else if (hasE == true) {
                                                        _settings.emplace_back(info, (enabled != 0));
                                                    } else if (hasR == true) {
                                                        _settings.emplace_back(info, Core::OptionalType<bool>{}, static_cast<OutputMode>(routeMode));
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

            private:
                void FromConfig(const Config& config)
                {
                    const string empty;

                    // Helper to find an existing entry in _settings by exact metadata match,
                    // or emplace a new metadata-only entry and return a reference to it.
                    auto findOrEmplace = [this](const Core::Messaging::Metadata& info) -> Control& {
                        ControlList::iterator index = _settings.begin();

                        while ((index != _settings.end()) && (static_cast<const Core::Messaging::Metadata&>(*index) != info)) {
                            index++;
                        }

                        if (index == _settings.end()) {
                            _settings.emplace_back(info);
                            index = std::prev(_settings.end());
                        }

                        return (*index);
                    };

                    if (config.Output.IsSet() == true) {
                        for (uint8_t typeValue = static_cast<uint8_t>(Core::Messaging::Metadata::type::TRACING);
                             typeValue <= static_cast<uint8_t>(Core::Messaging::Metadata::type::TELEMETRY);
                             ++typeValue) {
                            const Core::Messaging::Metadata::type type = static_cast<Core::Messaging::Metadata::type>(typeValue);
                            Core::Messaging::Metadata wildcard(type, empty, empty);
                            Control& entry = findOrEmplace(wildcard);
                            entry.SetRouting(config.Output.Value());
                        }
                    }

                    auto applySection = [&](const Config::Section& section, const Core::Messaging::Metadata::type msgType) {
                        if (section.Output.IsSet() == true) {
                            Core::Messaging::Metadata wildcard(msgType, empty, empty);
                            Control& entry = findOrEmplace(wildcard);
                            entry.SetRouting(section.Output.Value());
                        }
                        auto it = section.Settings.Elements();

                        while (it.Next() == true) {
                            Core::Messaging::Metadata info(msgType, it.Current().Category.Value(), it.Current().Module.Value());
                            const bool addEnabled = it.Current().Enabled.IsSet();
                            const bool addRouting = it.Current().Output.IsSet();

                            if ((addEnabled == true) || (addRouting == true)) {
                                Control& entry = findOrEmplace(info);

                                if (addEnabled == true) {
                                    entry.SetEnabled(it.Current().Enabled.Value());
                                }
                                if (addRouting == true) {
                                    entry.SetRouting(it.Current().Output.Value());
                                }
                            }
                        }
                    };

                    _adminLock.Lock();

                    if (config.Tracing.IsSet()   == true) { applySection(config.Tracing,   Core::Messaging::Metadata::type::TRACING);   }
                    if (config.Logging.IsSet()   == true) { applySection(config.Logging,   Core::Messaging::Metadata::type::LOGGING);   }
                    if (config.Reporting.IsSet() == true) { applySection(config.Reporting, Core::Messaging::Metadata::type::REPORTING); }
                    if (config.Assertion.IsSet() == true) { applySection(config.Assertion, Core::Messaging::Metadata::type::ASSERT);    }
                    if (config.Telemetry.IsSet() == true) { applySection(config.Telemetry, Core::Messaging::Metadata::type::TELEMETRY); }

                    _adminLock.Unlock();
                }

                void ToConfig(Config& config) const
                {
                    config.Tracing.Settings.Clear();
                    config.Logging.Settings.Clear();
                    config.Reporting.Settings.Clear();
                    config.Assertion.Settings.Clear();
                    config.Telemetry.Settings.Clear();

                    _adminLock.Lock();

                    for (auto it = _settings.crbegin(); it != _settings.crend(); ++it) {
                        if (it->Enabled().IsSet() == false) {
                            continue;  // routing-only entries are not reflected in the config output
                        }
                        if (it->Type() == Core::Messaging::Metadata::type::TRACING) {
                            config.Tracing.Settings.Add(Config::Section::Entry(it->Category(), it->Module(), it->Enabled().Value()));
                        }
                        else if (it->Type() == Core::Messaging::Metadata::type::LOGGING) {
                            config.Logging.Settings.Add(Config::Section::Entry(it->Category(), it->Module(), it->Enabled().Value()));
                        }
                        else if (it->Type() == Core::Messaging::Metadata::type::REPORTING) {
                            config.Reporting.Settings.Add(Config::Section::Entry(it->Category(), it->Module(), it->Enabled().Value()));
                        }
                        else if (it->Type() == Core::Messaging::Metadata::type::ASSERT) {
                            config.Assertion.Settings.Add(Config::Section::Entry(it->Category(), it->Module(), it->Enabled().Value()));
                        }
                        else if (it->Type() == Core::Messaging::Metadata::type::TELEMETRY) {
                            config.Telemetry.Settings.Add(Config::Section::Entry(it->Category(), it->Module(), it->Enabled().Value()));
                        }
                    }

                    _adminLock.Unlock();
                }

            private:
                mutable Core::CriticalSection _adminLock;
                ControlList _settings;
                string _path;
                string _identifier;
                uint16_t _socketPort;
                uint16_t _permission;
                uint8_t _mode;
                uint16_t _dataSize;
                uint16_t _metadataBufferSize;
                uint16_t _metadataSize;
                uint16_t _messageSize;
            };

            class EXTERNAL Client {
            public:
                Client() = delete;
                Client(Client&&) = delete;
                Client(const Client&) = delete;
                Client& operator=(Client&&) = delete;
                Client& operator=(const Client&) = delete;

                Client(const string& identifier, const uint32_t instanceId, const string& baseDirectory, const uint16_t socketPort = 0)
                    : _filenames(PrepareFilenames(baseDirectory, identifier, instanceId, socketPort))
                    , _dataBuffer()
                    , _channel(Core::NodeId(_filenames.metaData.c_str()), MessageUnit::Instance()._settings.MetadataBufferSize())
                {
                    ASSERT(MessageUnit::Instance()._settings.MetadataBufferSize() != 0);

                    const uint16_t dataSize = MessageUnit::Instance()._settings.DataSize();
                    if (dataSize != 0) {
                        _dataBuffer.reset(new MessageDataBuffer(identifier, instanceId, baseDirectory, dataSize, socketPort, false));
                    }

                    _channel.Open(Core::infinite);
                }
                ~Client() {
                    _channel.Close(100);
                }

            public:
                bool IsValid() const {
                    return ((_dataBuffer == nullptr || _dataBuffer->IsValid() == true) && _channel.IsOpen() == true);
                }

                void Validate()
                {
                    if (IsValid() == false) {
                        if ((_dataBuffer == nullptr) || (_dataBuffer->Validate() == true)) {
                            _channel.Open(Core::infinite);
                        }
                    }
                }

                uint32_t PopData(uint16_t& outLength, uint8_t* outValue)
                {
                    return (_dataBuffer != nullptr ? _dataBuffer->PopData(outLength, outValue) : static_cast<uint32_t>(Core::ERROR_UNAVAILABLE));
                }

                uint32_t Wait(const uint32_t waitTime)
                {
                    return (_dataBuffer != nullptr ? _dataBuffer->Wait(waitTime) : static_cast<uint32_t>(Core::ERROR_TIMEDOUT));
                }

                void Ring()
                {
                    if (_dataBuffer != nullptr) {
                        _dataBuffer->Ring();
                    }
                }

                void FlushDataBuffer()
                {
                    if (_dataBuffer != nullptr) {
                        _dataBuffer->FlushDataBuffer();
                    }
                }

                /**
                 * @brief Exchanges metadata with the server. Reader needs to register for notifications to recevie this message.
                 *        Passed buffer will be filled with data from the other side
                 *
                 * @param length length of the message
                 * @param value buffer
                 * @param maxLength maximum size of the buffer
                 * @return uint16_t how much data was written back to the buffer
                 */
                uint32_t Update(const uint32_t waitTime, const Core::Messaging::Metadata& control, const bool enabled)
                {
                    uint32_t result = Core::ERROR_ILLEGAL_STATE;

                    if (_channel.IsOpen() == true) {

                        const uint16_t metadataSize = MessageUnit::Instance()._settings.MetadataSize();
                        ASSERT(metadataSize != 0);
                        uint8_t* dataBuffer = static_cast<uint8_t*>(ALLOCA(metadataSize));

                        // We got a connection to the spawned process side, get the list of traces from
                        // there and send our settings from here...
                        Core::ProxyType<MetadataFrame> metaDataFrame(Core::ProxyType<MetadataFrame>::Create());

                        Core::FrameType<0> frame(dataBuffer, metadataSize, metadataSize);
                        Core::FrameType<0>::Writer writer(frame, 0);
                        writer.Number<metadataFrameProtocol>(metadataFrameProtocol::UPDATE);

                        Control message(control, enabled);
                        uint16_t length = message.Serialize(dataBuffer + writer.Offset(), metadataSize - writer.Offset());

                        if (length != 0) {
                            metaDataFrame->Parameters().Set(writer.Offset() + length, dataBuffer);
                            result = _channel.Invoke(metaDataFrame, waitTime);
                        }
                        else {
                            result = Core::ERROR_GENERAL;
                        }
                    }

                    return (result);
                }

                void Load(ControlList& info, const string& module) const
                {
                    if (_channel.IsOpen() == true) {

                        // We got a connection to the spawned process side, get the list of traces from
                        // there and send our settings from here...
                        Core::ProxyType<MetadataFrame> metaDataFrame(Core::ProxyType<MetadataFrame>::Create());

                        uint8_t buffer[64];
                        Core::FrameType<0> frame(buffer, sizeof(buffer), sizeof(buffer));
                        Core::FrameType<0>::Writer writer(frame, 0);

                        writer.Number<metadataFrameProtocol>(metadataFrameProtocol::CONTROLS);
                        writer.NullTerminatedText(module);

                        metaDataFrame->Parameters().Set(writer.Offset(), buffer);

                        uint32_t result = _channel.Invoke(metaDataFrame, Core::infinite);

                        if (result == Core::ERROR_NONE) {
                            uint16_t index = 0;
                            uint16_t bufferSize = metaDataFrame->Response().Length();
                            const uint8_t* buffer = metaDataFrame->Response().Value();

                            while (index < bufferSize) {
                                Control entry;
                                uint16_t length = entry.Deserialize(&(buffer[index]), bufferSize - index);
                                
                                if (length == 0) {
                                    TRACE_L1("Could not deserialize all controls !!!");
                                    index = bufferSize;
                                }
                                else {
                                    index += length;
                                    if (std::find(info.begin(), info.end(), entry) == info.end()) {
                                        info.emplace_back(entry);
                                    }
                                }
                            }

                            if (index != bufferSize) {
                                TRACE_L1("Could not deserialize all controls !!!");
                            }
                        }
                    }
                }

                void Modules(std::vector<string>& modules) const
                {
                    if (_channel.IsOpen() == true) {
                        Core::ProxyType<MetadataFrame> metaDataFrame(Core::ProxyType<MetadataFrame>::Create());

                        uint8_t buffer[1];
                        Core::FrameType<0> frame(buffer, sizeof(buffer), sizeof(buffer));
                        Core::FrameType<0>::Writer writer(frame, 0);

                        writer.Number<metadataFrameProtocol>(metadataFrameProtocol::MODULES);

                        metaDataFrame->Parameters().Set(writer.Offset(), buffer);

                        uint32_t result = _channel.Invoke(metaDataFrame, Core::infinite);

                        if (result == Core::ERROR_NONE) {
                            uint16_t bufferSize = metaDataFrame->Response().Length();
                            const uint8_t* buffer = metaDataFrame->Response().Value();

                            Core::FrameType<0> frame(const_cast<uint8_t*>(buffer), bufferSize, bufferSize);
                            Core::FrameType<0>::Reader reader(frame, 0);

                            uint8_t iterator = reader.Number<uint8_t>();

                            while(iterator > 0) {
                                const string& module = reader.NullTerminatedText();

                                if (std::find(modules.begin(), modules.end(), module) == modules.end()) {
                                    modules.push_back(module);
                                }
                                --iterator;
                            }
                        }
                    }
                }

            private:
                MessageFilenames _filenames;
                std::unique_ptr<MessageDataBuffer> _dataBuffer;
                mutable Core::IPCChannelClientType<Core::Void, false, true> _channel;
            };

        private:
            using Factories = std::unordered_map<Core::Messaging::Metadata::type, IEventFactory*>;

            // This is the listening end-point for metadata IPC (control enable/disable commands)
            class MetaDataBuffer : public Core::IPCChannelClientType<Core::Void, true, true> {
            private:
                using BaseClass = Core::IPCChannelClientType<Core::Void, true, true>;

                class MetadataFrameHandler : public Core::IIPCServer {
                public:
                    MetadataFrameHandler() = delete;
                    MetadataFrameHandler(const MetadataFrameHandler&) = delete;
                    MetadataFrameHandler& operator=(const MetadataFrameHandler&) = delete;

                    MetadataFrameHandler(MessageUnit& parent)
                        : _parent(parent) {
                    }
                    ~MetadataFrameHandler() override = default;

                public:
                    void Procedure(Core::IPCChannel& source, Core::ProxyType<Core::IIPC>& data) override
                    {
                        const uint16_t metadataBufferSize = _parent._settings.MetadataBufferSize();
                        ASSERT(metadataBufferSize != 0);
                        uint8_t* outBuffer = static_cast<uint8_t*>(ALLOCA(metadataBufferSize));

                        auto message = Core::ProxyType<MetadataFrame>(data);

                        Core::FrameType<0> frame(const_cast<uint8_t*>(message->Parameters().Value()), message->Parameters().Length(), message->Parameters().Length());
                        Core::FrameType<0>::Reader reader(frame, 0);

                        ASSERT(reader.HasData());
                        metadataFrameProtocol protocol = reader.Number<metadataFrameProtocol>();

                        if (protocol == metadataFrameProtocol::UPDATE) {
                            Control newSettings;
                            newSettings.Deserialize(reader.Data(), reader.Length());
                            _parent.Update(newSettings, newSettings.Enabled().Value());
                            message->Response().Set(0, nullptr);
                        }
                        else if (protocol == metadataFrameProtocol::CONTROLS) {
                            ASSERT(reader.HasData());
                            string module = reader.NullTerminatedText();
                            uint16_t length = _parent.Serialize(outBuffer, metadataBufferSize, module);
                            message->Response().Set(length, outBuffer);
                        }
                        else if (protocol == metadataFrameProtocol::MODULES) {
                            uint16_t length = _parent.Serialize(outBuffer, metadataBufferSize);
                            message->Response().Set(length, outBuffer);
                        }
                        else {
                            ASSERT(false);
                        }
                        source.ReportResponse(data);
                    }

                private:
                    MessageUnit& _parent;
                };

            public:
                MetaDataBuffer() = delete;
                MetaDataBuffer(const MetaDataBuffer&) = delete;
                MetaDataBuffer& operator=(const MetaDataBuffer&) = delete;

                MetaDataBuffer(MessageUnit& parent, const string& binding)
                    : BaseClass(Core::NodeId(binding.c_str()), parent._settings.MetadataBufferSize())
                    , _handler(parent)
                {
                    ASSERT(parent._settings.MetadataBufferSize() != 0);
                    _handler.AddRef();
                    CreateFactory<MetadataFrame>(1);
                    Register(MetadataFrame::Id(), Core::ProxyType<Core::IIPCServer>(_handler));
                    Open(Core::infinite);
                }
                ~MetaDataBuffer() override
                {
                    Close(Core::infinite);
                    Unregister(MetadataFrame::Id());
                    DestroyFactory<MetadataFrame>();
                    _handler.CompositRelease();
                }

            private:
                Core::ProxyObject<MetadataFrameHandler> _handler;
            };

        private:
            friend class Core::SingletonType<MessageUnit>;
            MessageUnit()
                : _adminLock()
                , _metaDataBuffer()
                , _dataBuffer()
                , _settings()
                , _direct()
#ifdef MESSAGING_EXTERNAL_OUTPUT
                , _externalInitialized(false)
                , _externalControls()
#endif
            {
            }

        public:
            MessageUnit(const MessageUnit&) = delete;
            MessageUnit& operator=(const MessageUnit&) = delete;

            static MessageUnit& Instance();

            ~MessageUnit() {
                ASSERT(_metaDataBuffer == nullptr);
            }

        public:
            const string& BasePath() const {
                return (_settings.BasePath());
            }

            const string& Identifier() const {
                return (_settings.Identifier());
            }

            uint16_t SocketPort() const {
                return (_settings.SocketPort());
            }

            uint16_t DataSize() const {
                return (_settings.DataSize());
            }

            uint16_t MessageSize() const {
                return (_settings.MessageSize());
            }

            uint32_t Open(const string& pathName, const Settings::Config& configuration, const bool background, const flush flushMode);
            uint32_t Open(const uint32_t instanceId);
            void Close();

            bool Default(const Core::Messaging::Metadata& control) const override;
            Core::Messaging::OutputMode DefaultOutput(const Core::Messaging::Metadata& metadata) const override;
            void Announce(const Core::Messaging::Metadata& metadata) override;
            void Push(const Core::Messaging::MessageInfo& messageInfo, const Core::Messaging::IEvent* message, Core::Messaging::OutputMode outputMode) override;
            void Push(const Core::Messaging::MessageInfo& messageInfo, const Core::Messaging::IEvent* message, const OutputTargets& targets);
            OutputTargets Targets(const Core::Messaging::Metadata& metadata, Core::Messaging::OutputMode outputMode, bool localEnabled) const;
#ifdef MESSAGING_EXTERNAL_OUTPUT
            bool ExternalEnabled(const Core::Messaging::Metadata& metadata) const;
#endif

        private:
            uint16_t Serialize(uint8_t* buffer, const uint16_t length, const string& module);
            uint16_t Serialize(uint8_t* buffer, const uint16_t length);
            void Update(const Core::Messaging::Metadata& control, const bool enable);
            void Update();
#ifdef MESSAGING_EXTERNAL_OUTPUT
            void InitializeExternal();
            void DeinitializeExternal();
#endif

        private:
            mutable Core::CriticalSection _adminLock;
            std::unique_ptr<MetaDataBuffer> _metaDataBuffer;
            std::unique_ptr<MessageDataBuffer> _dataBuffer;
            Settings _settings;
            DirectOutput _direct;
#ifdef MESSAGING_EXTERNAL_OUTPUT
            bool _externalInitialized;
            mutable std::map<std::tuple<string, uint8_t, string>, bool> _externalControls;
#endif
        };

    } // namespace Messaging
}

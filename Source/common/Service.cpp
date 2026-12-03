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

#include "Service.h"
#include "Channel.h"

namespace Thunder {

namespace PluginHost {

    /* static */ std::vector<string> Service::BuildLibrarySearchPaths(const string& systemRoot, const string& locator, const std::vector<string>& roots)
    {
        std::vector<string> result;

        if (locator.empty() == false) {
            const string normalized(Core::File::Normalize(locator, true));

            if (normalized.empty() == false) {
                const string rootPath(Core::Directory::Normalize(systemRoot));
                const bool absolute(Core::File::IsPathAbsolute(normalized));

                if (absolute == true) {
                    result.emplace_back(Core::File::Normalize(rootPath + normalized));
                } else {
                    for (const string& root : roots) {
                        const string path(root.empty() == false ? Core::Directory::Normalize(rootPath + root) : string());

                        if (path.empty() == false) {
                            result.emplace_back(path + normalized);
                        }
                    }
                }
            }
        }

        return (result);
    }

    PluginHost::Request::Request()
        : Web::Request()
        , _state(INCOMPLETE | mode::RESTFULL)
        , _service()
    {
    }

    void PluginHost::Request::Clear()
    {
        Web::Request::Clear();
        _state = INCOMPLETE | mode::RESTFULL;

        if (_service.IsValid()) {
            _service.Release();
        }
    }
    void PluginHost::Request::Set(const uint32_t errorCode, const Core::ProxyType<PluginHost::Service>& service, const mode type)
    {
        ASSERT(_service.IsValid() == false);
        ASSERT(State() == INCOMPLETE);

        if (service.IsValid() == true) {
            _state = COMPLETE | (type & 0xF0);
            _service = service;
        } else if ((errorCode == Core::ERROR_BAD_REQUEST) || (errorCode == Core::ERROR_NOT_EXIST)) {
            _state = OBLIVIOUS | (type & 0xF0);
        } else if (errorCode == Core::ERROR_INVALID_SIGNATURE) {
            _state = INVALID_VERSION | (type & 0xF0);
        } else if (errorCode == Core::ERROR_UNAVAILABLE) {
            _state = MISSING_CALLSIGN | (type & 0xF0);
        }
    }

    /* static */ Core::ProxyType<Core::IDispatch> IShell::Job::Create(IShell* shell, IShell::state toState, IShell::reason why)
    {
        return (Core::ProxyType<Core::IDispatch>(Core::ProxyType<IShell::Job>::Create(shell, toState, why)));
    }

    void Service::Notification(const string& message)
    {
        _notifierLock.Lock();

        ASSERT(message.empty() != true);
        {
            for (auto entry : _notifiers) {
                entry->Submit(message);
            }
        }

        _notifierLock.Unlock();
    }

    void Service::FileToServe(const Web::Request& request, Web::Response& response, const bool allowUnsafePath)
    {
        const string& webServiceRequest = request.Path;
        Web::MIMETypes result;
        Web::EncodingTypes encoding = Web::ENCODING_UNKNOWN;
        const string::size_type offset = _config.WebPrefix().length() + (_webURLPath.empty() ? 1 : _webURLPath.length() + 2);
        string fileToService = _webServerFilePath;
        if (webServiceRequest.length() == offset - 1) {
            // A directory URL needs a trailing slash for relative asset URLs to resolve correctly.
            response.ErrorCode = Web::STATUS_MOVED_PERMANENTLY;
            response.Message = _T("Moved Permanently");
            response.Location = webServiceRequest + '/' + (request.Query.IsSet() ? '?' + request.Query.Value() : EMPTY_STRING);
        } else if ((webServiceRequest.length() <= offset) || (Web::MIMETypeAndEncodingForFile(webServiceRequest.substr(offset, -1), fileToService, result, encoding) == false)) {
            Core::ProxyType<Web::FileBody> fileBody(IFactories::Instance().FileBody());

            // No filename gives, be default, we go for the index.html page..
            *fileBody = fileToService + _T("index.html");
            response.ContentType = Web::MIME_HTML;
            response.Body<Web::FileBody>(fileBody);
        } else {
            ASSERT(fileToService.length() >= _webServerFilePath.length());
            string normalizedPath = Core::File::Normalize(fileToService.substr(_webServerFilePath.length()), !allowUnsafePath);

            if (normalizedPath.empty() == false) {
                Core::ProxyType<Web::FileBody> fileBody(IFactories::Instance().FileBody());
                *fileBody = fileToService;
                response.ContentType = result;
                if (encoding != Web::ENCODING_UNKNOWN) {
                    response.ContentEncoding = encoding;
                }
                response.Body<Web::FileBody>(fileBody);
            } else {
                response.ErrorCode = Web::STATUS_BAD_REQUEST;
                response.Message = "Invalid Request";
            }
        }
    }

    bool Service::IsWebServerRequest(const string& segment) const
    {
        // The plugin prefix has already been matched by the caller.
        const string::size_type prefixLength = _config.WebPrefix().length();
        const string::size_type webLength = _webURLPath.length();
        const string::size_type pathLength = prefixLength + (webLength == 0 ? 0 : webLength + 1);

        return ((_webServerFilePath.empty() == false) && (segment.length() >= pathLength)
            && ((webLength == 0) || (segment.compare(prefixLength + 1, webLength, _webURLPath) == 0))
            && ((segment.length() == pathLength) || (segment[pathLength] == '/')));
    }
}

namespace Plugin {

    /* static */ Core::NodeId Config::IPV4UnicastNode(const string& ifname)
    {
        Core::AdapterIterator adapters;

        Core::IPV4AddressIterator result;

        if (ifname.empty() == false) {
            // Seems we neeed to bind to an interface
            // It might be an interface name, try to resolve it..
            while ((adapters.Next() == true) && (adapters.Name() != ifname)) {
                // Intentionally left empty...
            }

            if (adapters.IsValid() == true) {
                bool found = false;
                Core::IPV4AddressIterator index(adapters.IPV4Addresses());

                while ((found == false) && (index.Next() == true)) {
                    Core::NodeId current(index.Address());
                    if (current.IsMulticast() == false) {
                        result = index;
                        found = (current.IsLocalInterface() == false);
                    }
                }
            }
        } else {
            bool found = false;

            // time to find the public interface
            while ((found == false) && (adapters.Next() == true)) {
                Core::IPV4AddressIterator index(adapters.IPV4Addresses());

                while ((found == false) && (index.Next() == true)) {
                    Core::NodeId current(index.Address());
                    if ((current.IsMulticast() == false) && (current.IsLocalInterface() == false)) {
                        result = index;
                        found = true;
                    }
                }
            }
        }
        return (result.IsValid() ? result.Address() : Core::NodeId());
    }
}
}

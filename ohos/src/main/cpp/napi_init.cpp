/*
 * Copyright (c) 2024 Shenzhen Kaihong Digital Industry Development Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "napi/native_api.h"
#include "FFmpegKit.h"
#include "FFmpegKitConfig.h"
#include "FFprobeKit.h"
#include "MediaInformation.h"
#include "StreamInformation.h"
#include "StatisticsCallback.h"
#include "Statistics.h"


std::string parseJsToString(napi_env env, napi_value value) {
    std::string result;
    napi_valuetype type;
    napi_typeof(env, value, &type);
    if (type == napi_undefined) {
        return nullptr;
    }
    size_t length = 0;
    napi_status status = napi_get_value_string_utf8(env, value, nullptr, 0, &length);
    if (status != napi_ok) {
        return nullptr;
    }
    result.resize(length);
    status = napi_get_value_string_utf8(env, value, &result[0], length + 1, nullptr);
    if (status != napi_ok) {
        return nullptr;
    }
    return result;
}

struct CallbackData {
    napi_async_work asyncWork = nullptr;
    napi_deferred deferred = nullptr;
    std::string ffmpegCommand;
    int executeResult = INT_MAX;
};

static napi_value ExecuteFFmpeg(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1] = {nullptr};

    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);

    napi_value promise = nullptr;
    napi_deferred deferred = nullptr;
    napi_create_promise(env, &deferred, &promise);

    auto callbackData = new CallbackData();
    callbackData->deferred = deferred;
    callbackData->ffmpegCommand = parseJsToString(env, args[0]);

    napi_value resourceName = nullptr;
    napi_create_string_utf8(env, "ExecuteFFmpeg", NAPI_AUTO_LENGTH, &resourceName);

    // 创建异步任务
    napi_create_async_work(
        env, nullptr, resourceName,
        [](napi_env env, void *data) {
            CallbackData *callbackData = reinterpret_cast<CallbackData *>(data);
            auto session = ffmpegkit::FFmpegSession::create(
                ffmpegkit::FFmpegKitConfig::parseArguments(callbackData->ffmpegCommand.c_str()));
            ffmpegkit::FFmpegKitConfig::ffmpegExecute(session);
            auto returnCode = session->getReturnCode();
            if (ffmpegkit::ReturnCode::isSuccess(returnCode)) {
                callbackData->executeResult = 0;
            } else if (ffmpegkit::ReturnCode::isCancel(returnCode)) {
                callbackData->executeResult = 255;
            } else {
                callbackData->executeResult = -1;
            }
        },
        [](napi_env env, napi_status status, void *data) {
            CallbackData *callbackData = reinterpret_cast<CallbackData *>(data);
            napi_value result = nullptr;
            napi_create_int32(env, callbackData->executeResult, &result);
            napi_resolve_deferred(env, callbackData->deferred, result);
            napi_delete_async_work(env, callbackData->asyncWork);
            delete callbackData;
        },
        callbackData, &callbackData->asyncWork);
    // 将异步任务加入队列
    napi_queue_async_work(env, callbackData->asyncWork);
    return promise;
}

// === 带进度回调的 FFmpeg 执行 ===

struct ProgressCallbackData {
    napi_async_work asyncWork = nullptr;
    napi_deferred deferred = nullptr;
    napi_threadsafe_function tsfn = nullptr;
    std::string ffmpegCommand;
    int executeResult = INT_MAX;
};

// tsfn 回调：在主线程调用 JS 回调函数
static void CallJsProgress(napi_env env, napi_value js_cb, void *context, void *data) {
    if (env == nullptr || js_cb == nullptr) {
        return;
    }
    double time = *reinterpret_cast<double *>(data);
    delete reinterpret_cast<double *>(data);

    napi_value undefined = nullptr;
    napi_get_undefined(env, &undefined);
    napi_value argv[1] = {nullptr};
    napi_create_double(env, time, &argv[0]);
    napi_call_function(env, undefined, js_cb, 1, argv, nullptr);
}

static napi_value ExecuteFFmpegWithProgress(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2] = {nullptr};
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);

    napi_value promise = nullptr;
    napi_deferred deferred = nullptr;
    napi_create_promise(env, &deferred, &promise);

    auto callbackData = new ProgressCallbackData();
    callbackData->deferred = deferred;
    callbackData->ffmpegCommand = parseJsToString(env, args[0]);

    // 创建 ThreadSafeFunction，将 ETS 回调函数包装为线程安全调用
    napi_value workName = nullptr;
    napi_create_string_utf8(env, "FFmpegProgressCallback", NAPI_AUTO_LENGTH, &workName);
    napi_create_threadsafe_function(
        env, args[1], nullptr, workName, 0, 1,
        nullptr, nullptr, nullptr, CallJsProgress, &callbackData->tsfn);

    napi_value resourceName = nullptr;
    napi_create_string_utf8(env, "ExecuteFFmpegWithProgress", NAPI_AUTO_LENGTH, &resourceName);

    napi_create_async_work(
        env, nullptr, resourceName,
        [](napi_env env, void *data) {
            ProgressCallbackData *callbackData = reinterpret_cast<ProgressCallbackData *>(data);

            // 创建带 StatisticsCallback 的 FFmpegSession
            napi_threadsafe_function tsfn = callbackData->tsfn;
            auto session = ffmpegkit::FFmpegSession::create(
                ffmpegkit::FFmpegKitConfig::parseArguments(callbackData->ffmpegCommand.c_str()),
                nullptr, nullptr,
                [tsfn](const std::shared_ptr<ffmpegkit::Statistics> statistics) {
                    if (statistics && tsfn != nullptr) {
                        double *time = new double(statistics->getTime());
                        napi_acquire_threadsafe_function(tsfn);
                        napi_call_threadsafe_function(tsfn, time, napi_tsfn_nonblocking);
                        napi_release_threadsafe_function(tsfn, napi_tsfn_release);
                    }
                });

            ffmpegkit::FFmpegKitConfig::ffmpegExecute(session);
            auto returnCode = session->getReturnCode();
            if (ffmpegkit::ReturnCode::isSuccess(returnCode)) {
                callbackData->executeResult = 0;
            } else if (ffmpegkit::ReturnCode::isCancel(returnCode)) {
                callbackData->executeResult = 255;
            } else {
                callbackData->executeResult = -1;
            }
        },
        [](napi_env env, napi_status status, void *data) {
            ProgressCallbackData *callbackData = reinterpret_cast<ProgressCallbackData *>(data);

            // 释放 tsfn
            napi_release_threadsafe_function(callbackData->tsfn, napi_tsfn_release);

            napi_value result = nullptr;
            napi_create_int32(env, callbackData->executeResult, &result);
            napi_resolve_deferred(env, callbackData->deferred, result);
            napi_delete_async_work(env, callbackData->asyncWork);
            delete callbackData;
        },
        callbackData, &callbackData->asyncWork);

    napi_queue_async_work(env, callbackData->asyncWork);
    return promise;
}

static napi_value CancelFFmpeg(napi_env env, napi_callback_info info) {
    ffmpegkit::FFmpegKit::cancel();
    napi_value result = nullptr;
    napi_get_undefined(env, &result);
    return result;
}

// 辅助：string → napi_value
static napi_value str_to_napi(napi_env env, const std::string &s) {
    napi_value v = nullptr;
    napi_create_string_utf8(env, s.c_str(), s.length(), &v);
    return v;
}

// 辅助：可选 string → napi_value（null 转 undefined）
static napi_value opt_str_to_napi(napi_env env, const std::shared_ptr<std::string> &s) {
    if (s == nullptr) {
        napi_value v = nullptr;
        napi_get_undefined(env, &v);
        return v;
    }
    return str_to_napi(env, *s);
}

static napi_value GetMediaInfo(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1] = {nullptr};
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    std::string path = parseJsToString(env, args[0]);

    auto session = ffmpegkit::FFprobeKit::getMediaInformation(path);
    auto mediaInfo = session->getMediaInformation();

    napi_value result = nullptr;
    napi_create_object(env, &result);

    if (mediaInfo == nullptr) {
        return result;
    }

    // format 级别信息
    napi_set_property(env, result, str_to_napi(env, "duration"), opt_str_to_napi(env, mediaInfo->getDuration()));
    napi_set_property(env, result, str_to_napi(env, "bitrate"), opt_str_to_napi(env, mediaInfo->getBitrate()));

    // 遍历 streams，找第一个视频轨道
    auto streams = mediaInfo->getStreams();
    if (streams != nullptr) {
        for (const auto &stream : *streams) {
            auto type = stream->getType();
            if (type != nullptr && *type == "video") {
                napi_set_property(env, result, str_to_napi(env, "width"), opt_str_to_napi(env, stream->getWidth() ? std::make_shared<std::string>(std::to_string(*stream->getWidth())) : nullptr));
                napi_set_property(env, result, str_to_napi(env, "height"), opt_str_to_napi(env, stream->getHeight() ? std::make_shared<std::string>(std::to_string(*stream->getHeight())) : nullptr));
                napi_set_property(env, result, str_to_napi(env, "codec"), opt_str_to_napi(env, stream->getCodec()));
                napi_set_property(env, result, str_to_napi(env, "pix_fmt"), opt_str_to_napi(env, stream->getFormat()));
                napi_set_property(env, result, str_to_napi(env, "color_primaries"), opt_str_to_napi(env, stream->getStringProperty("color_primaries")));
                napi_set_property(env, result, str_to_napi(env, "color_transfer"), opt_str_to_napi(env, stream->getStringProperty("color_transfer")));
                napi_set_property(env, result, str_to_napi(env, "color_space"), opt_str_to_napi(env, stream->getStringProperty("color_space")));
                break;
            }
        }
    }

    return result;
}

static napi_value GetFFmpegLog(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1] = {nullptr};
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    std::string path = parseJsToString(env, args[0]);

    std::string cmd = "-i " + path;
    auto session = ffmpegkit::FFmpegKit::execute(cmd);
    std::string logs = session->getAllLogsAsString();

    napi_value result = nullptr;
    napi_create_string_utf8(env, logs.c_str(), logs.length(), &result);
    return result;
}

EXTERN_C_START
static napi_value Init(napi_env env, napi_value exports) {
    napi_property_descriptor desc[] = {
        {"executeFFmpeg", nullptr, ExecuteFFmpeg, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"executeFFmpegWithProgress", nullptr, ExecuteFFmpegWithProgress, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"cancelFFmpeg", nullptr, CancelFFmpeg, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"getMediaInfo", nullptr, GetMediaInfo, nullptr, nullptr, nullptr, napi_default, nullptr},
        {"getFFmpegLog", nullptr, GetFFmpegLog, nullptr, nullptr, nullptr, napi_default, nullptr}
    };
    napi_define_properties(env, exports, sizeof(desc) / sizeof(desc[0]), desc);
    return exports;
}
EXTERN_C_END

static napi_module demoModule = {
    .nm_version = 1,
    .nm_flags = 0,
    .nm_filename = nullptr,
    .nm_register_func = Init,
    .nm_modname = "videocompress",
    .nm_priv = ((void *)0),
    .reserved = {0},
};

extern "C" __attribute__((constructor)) void RegisterEntryModule(void) { napi_module_register(&demoModule); }

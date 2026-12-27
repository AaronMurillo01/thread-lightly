
#pragma once

#include "client_sim.hpp"
#include "hr_service.hpp"
#include "../queue/thread_pool.hpp"

#include <future>
#include <memory>
#include <string>
#include <utility>

namespace thread_lightly::hr {

inline HrResponse makeInternalErrorResponse(
    const HrRequest& request,
    const std::string& message)
{
    HrResponse response;
    response.request_id = request.request_id;
    response.status = HrStatus::INTERNAL_ERROR;
    response.message = message;
    return response;
}

// Adapts the synchronous RequestSink interface to the asynchronous ThreadPool. The calling client waits for its worker's response.
inline RequestSink makeThreadPoolRequestSink(
    HrService& service,
    thread_lightly::ThreadPool& pool)
{
    return [&service, &pool](const HrRequest& request) -> HrResponse {
        auto result = std::make_shared<std::promise<HrResponse>>();
        std::future<HrResponse> response_future = result->get_future();

        // Copy the request so the worker owns its own copy.
        HrRequest request_copy = request;

        try {
            pool.submit(thread_lightly::Task{
                request.request_id,
                [&service, result, request_copy]() {
                    try {
                        result->set_value(
                            service.handleRequest(request_copy)
                        );
                    }
                    catch (const std::exception& ex) {
                        result->set_value(
                            makeInternalErrorResponse(
                                request_copy,
                                ex.what()
                            )
                        );
                    }
                    catch (...) {
                        result->set_value(
                            makeInternalErrorResponse(
                                request_copy,
                                "Unknown exception while processing request."
                            )
                        );
                    }
                }
            });
        }
        catch (const std::exception& ex) {
            return makeInternalErrorResponse(
                request,
                std::string("Failed to submit request: ") + ex.what()
            );
        }
        catch (...) {
            return makeInternalErrorResponse(
                request,
                "Unknown error while submitting request."
            );
        }

        // Wait until a worker has processed this request.
        return response_future.get();
    };
}

}

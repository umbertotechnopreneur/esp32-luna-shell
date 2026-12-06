/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#ifdef ESP_PLATFORM
#include "esp_http_server.h"

namespace CODY::OpenAISetupWebPage {

esp_err_t send_login(httpd_req_t *request);
esp_err_t send_home(httpd_req_t *request);
esp_err_t send_styles(httpd_req_t *request);
esp_err_t send_script(httpd_req_t *request);
esp_err_t send_muse(httpd_req_t *request);
esp_err_t send_feedback(httpd_req_t *request, const char *status, const char *title,
                        const char *message, bool retry);
esp_err_t apply_preferences(const char *setting, const char *value);

} // namespace CODY::OpenAISetupWebPage
#endif

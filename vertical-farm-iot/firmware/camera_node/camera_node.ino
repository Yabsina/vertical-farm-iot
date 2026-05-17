#include "esp_camera.h"
#include <WiFi.h>
#include "esp_http_server.h"

// ===========================
// CAMERA MODEL
// ===========================
#define CAMERA_MODEL_AI_THINKER

// AI Thinker ESP32-CAM Pins
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27

#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5

#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

// ===========================
// WIFI DETAILS
// ===========================
// WiFi credentials are kept in config.h (excluded from git for security).
// Copy config.example.h to config.h and fill in your own SSID and password.
#include "config.h"

// ===========================
// HTTP SERVER HANDLE
// ===========================
httpd_handle_t camera_httpd = NULL;

// ===========================
// STREAM HANDLER
// ===========================
static esp_err_t stream_handler(httpd_req_t *req)
{
    camera_fb_t * fb = NULL;
    esp_err_t res = ESP_OK;

    res = httpd_resp_set_type(req,
        "multipart/x-mixed-replace; boundary=frame");

    if(res != ESP_OK){
        return res;
    }

    while(true){

        fb = esp_camera_fb_get();

        if (!fb) {
            Serial.println("Camera capture failed");
            return ESP_FAIL;
        }

        res = httpd_resp_send_chunk(req,
            "--frame\r\n", 9);

        if(res == ESP_OK){

            char part_buf[64];

            size_t hlen = snprintf(
                part_buf,
                64,
                "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
                fb->len
            );

            res = httpd_resp_send_chunk(req,
                part_buf,
                hlen);
        }

        if(res == ESP_OK){
            res = httpd_resp_send_chunk(
                req,
                (const char *)fb->buf,
                fb->len
            );
        }

        if(res == ESP_OK){
            res = httpd_resp_send_chunk(req,
                "\r\n",
                2);
        }

        esp_camera_fb_return(fb);

        if(res != ESP_OK){
            break;
        }
    }

    return res;
}

// ===========================
// JPG SNAPSHOT HANDLER
// ===========================
static esp_err_t jpg_handler(httpd_req_t *req)
{
    camera_fb_t * fb = esp_camera_fb_get();

    if (!fb) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "image/jpeg");

    httpd_resp_send(
        req,
        (const char *)fb->buf,
        fb->len
    );

    esp_camera_fb_return(fb);

    return ESP_OK;
}

// ===========================
// HOME PAGE
// ===========================
static esp_err_t index_handler(httpd_req_t *req)
{
    const char* html =
        "<html>"
        "<head><title>ESP32 Camera</title></head>"
        "<body style='text-align:center;'>"
        "<h1>ESP32-CAM Live Stream</h1>"
        "<img src='/stream' width='640'>"
        "<br><br>"
        "<a href='/jpg'>Take Snapshot</a>"
        "</body>"
        "</html>";

    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, html, strlen(html));

    return ESP_OK;
}

// ===========================
// START CAMERA SERVER
// ===========================
void startCameraServer()
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();

    httpd_uri_t index_uri = {
        .uri       = "/",
        .method    = HTTP_GET,
        .handler   = index_handler,
        .user_ctx  = NULL
    };

    httpd_uri_t jpg_uri = {
        .uri       = "/jpg",
        .method    = HTTP_GET,
        .handler   = jpg_handler,
        .user_ctx  = NULL
    };

    httpd_uri_t stream_uri = {
        .uri       = "/stream",
        .method    = HTTP_GET,
        .handler   = stream_handler,
        .user_ctx  = NULL
    };

    if (httpd_start(&camera_httpd, &config) == ESP_OK) {

        httpd_register_uri_handler(
            camera_httpd,
            &index_uri
        );

        httpd_register_uri_handler(
            camera_httpd,
            &jpg_uri
        );

        httpd_register_uri_handler(
            camera_httpd,
            &stream_uri
        );
    }
}

// ===========================
// SETUP
// ===========================
void setup()
{
    Serial.begin(115200);
    Serial.setDebugOutput(true);

    camera_config_t config;

    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer = LEDC_TIMER_0;

    config.pin_d0 = Y2_GPIO_NUM;
    config.pin_d1 = Y3_GPIO_NUM;
    config.pin_d2 = Y4_GPIO_NUM;
    config.pin_d3 = Y5_GPIO_NUM;
    config.pin_d4 = Y6_GPIO_NUM;
    config.pin_d5 = Y7_GPIO_NUM;
    config.pin_d6 = Y8_GPIO_NUM;
    config.pin_d7 = Y9_GPIO_NUM;

    config.pin_xclk = XCLK_GPIO_NUM;
    config.pin_pclk = PCLK_GPIO_NUM;
    config.pin_vsync = VSYNC_GPIO_NUM;
    config.pin_href = HREF_GPIO_NUM;

    config.pin_sscb_sda = SIOD_GPIO_NUM;
    config.pin_sscb_scl = SIOC_GPIO_NUM;

    config.pin_pwdn = PWDN_GPIO_NUM;
    config.pin_reset = RESET_GPIO_NUM;

    config.xclk_freq_hz = 20000000;
    config.pixel_format = PIXFORMAT_JPEG;

    if(psramFound()) {
        config.frame_size = FRAMESIZE_VGA;
        config.jpeg_quality = 10;
        config.fb_count = 2;
    } else {
        config.frame_size = FRAMESIZE_QVGA;
        config.jpeg_quality = 12;
        config.fb_count = 1;
    }

    // Initialize Camera
    esp_err_t err = esp_camera_init(&config);

    if (err != ESP_OK) {

        Serial.printf(
            "Camera init failed with error 0x%x",
            err
        );

        return;
    }

    // Connect to WiFi
    WiFi.begin(ssid, password);

    Serial.print("Connecting to WiFi");

    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }

    Serial.println("");
    Serial.println("WiFi connected");

    Serial.print("Open Browser: http://");
    Serial.println(WiFi.localIP());

    // Start Camera Server
    startCameraServer();
}

// ===========================
// LOOP
// ===========================
void loop()
{
    delay(1);
}
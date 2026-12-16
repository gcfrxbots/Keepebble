package com.keepebble.companion.ui

import android.annotation.SuppressLint
import android.app.Activity
import android.content.Intent
import android.os.Bundle
import android.webkit.CookieManager
import android.webkit.WebResourceRequest
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.viewinterop.AndroidView
import com.keepebble.core.auth.GpsOAuthClient

/**
 * Embedded Google EmbeddedSetup WebView that captures the oauth_token cookie once sign-in finishes,
 * allowing zero-server Master Token exchange right on the phone (supporting 2FA and passkeys).
 */
class GoogleSignInActivity : ComponentActivity() {
    private var completed = false

    @OptIn(ExperimentalMaterial3Api::class)
    @SuppressLint("SetJavaScriptEnabled")
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        // Start from a clean cookie jar so we detect the freshly issued oauth_token cookie.
        val cookieManager = CookieManager.getInstance()
        cookieManager.setAcceptCookie(true)
        cookieManager.removeAllCookies(null)
        cookieManager.flush()

        val prefilledEmail = intent.getStringExtra(EXTRA_EMAIL).orEmpty()

        setContent {
            var loading by remember { mutableStateOf(true) }

            Scaffold(
                topBar = {
                    TopAppBar(
                        title = { Text("Sign in to Google Keep") },
                        navigationIcon = {
                            IconButton(onClick = { finish() }) {
                                Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Back")
                            }
                        },
                    )
                },
            ) { padding ->
                Column(
                    modifier = Modifier
                        .fillMaxSize()
                        .padding(padding),
                ) {
                    if (loading) {
                        LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
                    }

                    AndroidView(
                        modifier = Modifier.fillMaxSize(),
                        factory = { ctx ->
                            WebView(ctx).apply {
                                settings.javaScriptEnabled = true
                                settings.domStorageEnabled = true
                                settings.userAgentString = settings.userAgentString.replace("; wv", "")
                                cookieManager.setAcceptThirdPartyCookies(this, true)

                                webViewClient = object : WebViewClient() {
                                    override fun shouldOverrideUrlLoading(
                                        view: WebView?,
                                        request: WebResourceRequest?,
                                    ): Boolean {
                                        checkForOAuthCookie(prefilledEmail)
                                        return false
                                    }

                                    override fun onPageFinished(view: WebView?, url: String?) {
                                        loading = false
                                        checkForOAuthCookie(prefilledEmail)
                                    }
                                }

                                loadUrl(GpsOAuthClient.EMBEDDED_SETUP_URL)
                            }
                        },
                    )
                }
            }
        }
    }

    private fun checkForOAuthCookie(prefilledEmail: String) {
        if (completed) return
        val cookieHeader = CookieManager.getInstance()
            .getCookie("https://accounts.google.com")
            .orEmpty()
        val oauthToken = parseCookieValue(cookieHeader, "oauth_token")
        if (!oauthToken.isNullOrBlank()) {
            completed = true
            setResult(
                Activity.RESULT_OK,
                Intent().apply {
                    putExtra(EXTRA_OAUTH_TOKEN, oauthToken)
                    putExtra(EXTRA_EMAIL, prefilledEmail)
                },
            )
            finish()
        }
    }

    private fun parseCookieValue(cookieHeader: String, name: String): String? {
        for (part in cookieHeader.split(';')) {
            val trimmed = part.trim()
            val eq = trimmed.indexOf('=')
            if (eq > 0) {
                val key = trimmed.substring(0, eq).trim()
                if (key == name) {
                    return trimmed.substring(eq + 1).trim()
                }
            }
        }
        return null
    }

    companion object {
        const val EXTRA_EMAIL = "extra_email"
        const val EXTRA_OAUTH_TOKEN = "extra_oauth_token"
    }
}

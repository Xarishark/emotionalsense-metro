package com.burnermanx.emotionalsense.metro

import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import java.io.File

data class LauncherUiState(
    val screen: LauncherActivity.Screen,
    val theme: MetroTheme,
    val edition: String,
    val snapshots: Map<String, ModuleState.StatusSnapshot>,
    val readyEditions: List<String>,
    val kitPresent: Boolean,
    val setupBack: Boolean,
    val selectedIsoName: String?,
    val isoStatusKind: String,
    val isoStatusText: String,
    val canPrepare: Boolean,
    val progressFrac: Float,
    val progressLabel: String,
    val lastLog: String,
    val busy: Boolean,
    val message: String,
    val optionsTab: Int,
    val cfg: Map<String, Any>,
    val touchMode: String,
    val touchLayout: String = "adaptive",
    val touchHaptics: String = "medium",
    val languageTick: Int,
    val switchingGame: Boolean = false,
    val installWarningMissingEdition: String? = null,
    val showCalibPrompt: Boolean = false,
)

@Composable
fun MetroComposeTheme(
    theme: MetroTheme,
    content: @Composable () -> Unit,
) {
    val isDark = theme.name == "dark"
    val scheme = if (isDark) {
        darkColorScheme(
            primary = Color(theme.accent),
            onPrimary = Color(theme.onBand),
            secondary = Color(theme.accent2),
            background = Color(0xFF09090D),
            surface = Color(theme.chip),
            onBackground = Color(theme.text),
            onSurface = Color(theme.text),
            outline = Color(theme.chipEdge),
            error = Color(theme.err),
        )
    } else {
        lightColorScheme(
            primary = Color(theme.accent),
            onPrimary = Color(theme.onBand),
            secondary = Color(theme.accent2),
            background = Color(0xFFFAF6EC),
            surface = Color(theme.chip),
            onBackground = Color(theme.text),
            onSurface = Color(theme.text),
            outline = Color(theme.chipEdge),
            error = Color(theme.err),
        )
    }
    MaterialTheme(colorScheme = scheme, content = content)
}

@Composable
fun MetroLauncherScreen(
    state: LauncherUiState,
    assets: MetroAssets,
    onToggleTheme: () -> Unit,
    onSelectEdition: (String) -> Unit,
    onPlay: () -> Unit,
    onInstall: () -> Unit,
    onPrepareCurrent: () -> Unit,
    onPickIso: () -> Unit,
    onPrepareFromSetup: () -> Unit,
    onOpenOptions: () -> Unit,
    onOpenSetup: () -> Unit,
    onCancelJob: () -> Unit,
    onBack: () -> Unit,
    onSelectTab: (Int) -> Unit,
    onOptionStep: (String, Int) -> Unit,
    onOptionSet: (String, Any) -> Unit,
    onExportLogs: () -> Unit,
    onCalibrateAv: () -> Unit = {},
    onDismissInstallWarning: () -> Unit = {},
    onPrepareMissingAndInstall: () -> Unit = {},
    onInstallAnyway: () -> Unit = {},
    onCalibratePromptNow: () -> Unit = {},
    onCalibratePromptLater: () -> Unit = {},
) {
    val t = state.theme
    val isDark = t.name == "dark"

    if (state.switchingGame) {
        Box(modifier = Modifier.fillMaxSize().background(Color.Black))
        return
    }

    MetroComposeTheme(t) {
        val bgBitmap = remember(t.name) { assets.bitmap(t.name, "bg").asImageBitmap() }
        val scrimBrush = remember(isDark) {
            if (isDark) {
                Brush.verticalGradient(
                    colors = listOf(Color(0x840B0B10), Color(0xB80B0B10), Color(0xEA09090D)),
                )
            } else {
                Brush.verticalGradient(
                    colors = listOf(Color(0xB4FAF8F2), Color(0xD4FAF8F2), Color(0xEEFAF6EC)),
                )
            }
        }
        val topGlowBrush = remember(isDark, t.accent) {
            if (isDark) {
                Brush.verticalGradient(
                    colors = listOf(Color(t.accent).copy(alpha = 0.14f), Color.Transparent),
                )
            } else {
                Brush.verticalGradient(
                    colors = listOf(Color(t.barA).copy(alpha = 0.12f), Color.Transparent),
                )
            }
        }
        val wordmarkFamily = remember(assets) {
            assets.latin?.let { FontFamily(it) } ?: FontFamily.SansSerif
        }
        val navBottomPadding = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()

        Box(modifier = Modifier.fillMaxSize()) {
            Image(
                bitmap = bgBitmap,
                contentDescription = null,
                contentScale = ContentScale.Crop,
                modifier = Modifier.fillMaxSize(),
            )
            Box(
                modifier = Modifier
                    .fillMaxSize()
                    .background(scrimBrush),
            )
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(180.dp)
                    .background(topGlowBrush),
            )

            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .windowInsetsPadding(WindowInsets.statusBars)
                    .windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Horizontal))
                    .padding(horizontal = 18.dp)
                    .padding(top = 10.dp),
            ) {
                // Header bar with wordmark, version pill, and 1-tap sun/moon theme switcher
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Column(modifier = Modifier.weight(1f)) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Text(
                                text = "EMOTIONALSENSE-",
                                color = Color(t.titleA),
                                fontFamily = wordmarkFamily,
                                fontWeight = FontWeight.Bold,
                                fontSize = 20.sp,
                                letterSpacing = 0.8.sp,
                                maxLines = 1,
                            )
                            Text(
                                text = "METRO",
                                color = Color(t.titleB),
                                fontFamily = wordmarkFamily,
                                fontWeight = FontWeight.Bold,
                                fontSize = 20.sp,
                                letterSpacing = 0.8.sp,
                                maxLines = 1,
                            )
                        }
                        Spacer(modifier = Modifier.height(2.dp))
                        Text(
                            text = "v${BuildConfig.VERSION_NAME}",
                            color = readableDim(t),
                            fontSize = 12.5.sp,
                            fontWeight = FontWeight.SemiBold,
                            letterSpacing = 0.6.sp,
                        )
                    }

                    val themeButtonBg by animateColorAsState(
                        targetValue = frostedSurfaceColor(t, alpha = if (isDark) 0.78f else 0.88f),
                        animationSpec = tween(200),
                        label = "themeBtnBg",
                    )
                    val themeButtonBorder by animateColorAsState(
                        targetValue = Color(t.chipEdge).copy(alpha = 0.75f),
                        animationSpec = tween(200),
                        label = "themeBtnBorder",
                    )
                    val themeChoice = state.cfg["theme"] as? String ?: "system"
                    val themeDesc = when (themeChoice) {
                        "system" -> "${Txt.s("nav.theme")}: ${Txt.s("val.system")} (${Txt.s("val.${t.name}")})"
                        "dark" -> "${Txt.s("nav.theme")}: ${Txt.s("val.dark")}"
                        else -> "${Txt.s("nav.theme")}: ${Txt.s("val.light")}"
                    }
                    Surface(
                        shape = CircleShape,
                        color = themeButtonBg,
                        border = BorderStroke(1.dp, themeButtonBorder),
                        modifier = Modifier
                            .size(42.dp)
                            .clip(CircleShape)
                            .semantics(mergeDescendants = true) { contentDescription = themeDesc }
                            .clickable(onClick = onToggleTheme),
                    ) {
                        Box(contentAlignment = Alignment.Center) {
                            when (themeChoice) {
                                "system" -> Text(
                                    text = "A",
                                    color = Color(t.text),
                                    fontSize = 17.sp,
                                    fontWeight = FontWeight.Bold,
                                )
                                "dark" -> Icon(
                                    painter = painterResource(R.drawable.ic_theme_moon),
                                    contentDescription = null,
                                    tint = Color(t.text),
                                    modifier = Modifier.size(21.dp),
                                )
                                else -> Icon(
                                    painter = painterResource(R.drawable.ic_theme_sun),
                                    contentDescription = null,
                                    tint = Color(t.text),
                                    modifier = Modifier.size(21.dp),
                                )
                            }
                        }
                    }
                }

                Spacer(modifier = Modifier.height(14.dp))

                AnimatedContent(
                    targetState = state.screen,
                    transitionSpec = { fadeIn(tween(180)) togetherWith fadeOut(tween(130)) },
                    modifier = Modifier.weight(1f),
                    label = "screenTransition",
                ) { activeScreen ->
                    when (activeScreen) {
                        LauncherActivity.Screen.PLAY -> PlayScreen(
                            state = state,
                            bottomInset = navBottomPadding,
                            onSelectEdition = onSelectEdition,
                            onPlay = onPlay,
                            onInstall = onInstall,
                            onPrepareCurrent = onPrepareCurrent,
                            onPickIsoForMissing = onOpenSetup,
                            onOpenOptions = onOpenOptions,
                            onOpenSetup = onOpenSetup,
                        )
                        LauncherActivity.Screen.SETUP -> SetupScreen(
                            state = state,
                            bottomInset = navBottomPadding,
                            onPickIso = onPickIso,
                            onPrepare = onPrepareFromSetup,
                            onBack = onBack,
                        )
                        LauncherActivity.Screen.LOADING -> LoadingScreen(
                            state = state,
                            bottomInset = navBottomPadding,
                            onCancel = onCancelJob,
                        )
                        LauncherActivity.Screen.OPTIONS -> OptionsScreen(
                            state = state,
                            bottomInset = navBottomPadding,
                            onBack = onBack,
                            onSelectEdition = onSelectEdition,
                            onSelectTab = onSelectTab,
                            onOptionStep = onOptionStep,
                            onOptionSet = onOptionSet,
                            onExportLogs = onExportLogs,
                            onCalibrateAv = onCalibrateAv,
                        )
                    }
                }
            }

            state.installWarningMissingEdition?.let { missingEd ->
                val missingName = Edition.shortName(missingEd)
                AlertDialog(
                    onDismissRequest = onDismissInstallWarning,
                    containerColor = Color(t.chip),
                    titleContentColor = Color(t.text),
                    textContentColor = Color(t.text),
                    shape = RoundedCornerShape(20.dp),
                    title = {
                        Text(
                            text = Txt.s("android.install.partial.title"),
                            fontWeight = FontWeight.Bold,
                            fontSize = 18.sp,
                        )
                    },
                    text = {
                        Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                            Text(
                                text = Txt.s("android.install.partial.body", "name" to missingName),
                                color = readableDim(t),
                                fontSize = 14.sp,
                                lineHeight = 20.sp,
                            )
                            Button(
                                onClick = onPrepareMissingAndInstall,
                                shape = RoundedCornerShape(12.dp),
                                colors = ButtonDefaults.buttonColors(
                                    containerColor = Color(t.accent),
                                    contentColor = Color(t.onBand),
                                ),
                                modifier = Modifier.fillMaxWidth(),
                            ) {
                                Text(
                                    text = Txt.s("android.install.partial.prepare_and_install", "name" to missingName),
                                    fontWeight = FontWeight.Bold,
                                    textAlign = TextAlign.Center,
                                )
                            }
                            OutlinedButton(
                                onClick = onInstallAnyway,
                                shape = RoundedCornerShape(12.dp),
                                border = BorderStroke(1.dp, Color(t.chipEdge)),
                                colors = ButtonDefaults.outlinedButtonColors(contentColor = Color(t.text)),
                                modifier = Modifier.fillMaxWidth(),
                            ) {
                                Text(
                                    text = Txt.s("android.install.partial.continue"),
                                    fontWeight = FontWeight.SemiBold,
                                    textAlign = TextAlign.Center,
                                )
                            }
                        }
                    },
                    confirmButton = {},
                    dismissButton = {
                        TextButton(onClick = onDismissInstallWarning) {
                            Text(
                                text = Txt.s("prepare.cancel"),
                                color = readableDim(t),
                                fontWeight = FontWeight.SemiBold,
                            )
                        }
                    },
                )
            }

            if (state.showCalibPrompt) {
                AlertDialog(
                    onDismissRequest = onCalibratePromptLater,
                    containerColor = Color(t.chip),
                    titleContentColor = Color(t.text),
                    textContentColor = Color(t.text),
                    shape = RoundedCornerShape(20.dp),
                    title = {
                        Text(
                            text = Txt.s("calib.prompt.title"),
                            fontWeight = FontWeight.Bold,
                            fontSize = 18.sp,
                        )
                    },
                    text = {
                        Column(verticalArrangement = Arrangement.spacedBy(12.dp)) {
                            Text(
                                text = Txt.s("calib.prompt.body"),
                                color = readableDim(t),
                                fontSize = 14.sp,
                                lineHeight = 20.sp,
                            )
                            Button(
                                onClick = onCalibratePromptNow,
                                shape = RoundedCornerShape(12.dp),
                                colors = ButtonDefaults.buttonColors(
                                    containerColor = Color(t.accent),
                                    contentColor = Color(t.onBand),
                                ),
                                modifier = Modifier.fillMaxWidth(),
                            ) {
                                Text(
                                    text = Txt.s("calib.prompt.now"),
                                    fontWeight = FontWeight.Bold,
                                    textAlign = TextAlign.Center,
                                )
                            }
                            OutlinedButton(
                                onClick = onCalibratePromptLater,
                                shape = RoundedCornerShape(12.dp),
                                border = BorderStroke(1.dp, Color(t.chipEdge)),
                                colors = ButtonDefaults.outlinedButtonColors(contentColor = Color(t.text)),
                                modifier = Modifier.fillMaxWidth(),
                            ) {
                                Text(
                                    text = Txt.s("calib.prompt.later"),
                                    fontWeight = FontWeight.SemiBold,
                                    textAlign = TextAlign.Center,
                                )
                            }
                        }
                    },
                    confirmButton = {},
                    dismissButton = {},
                )
            }
        }
    }
}

@Composable
private fun PlayScreen(
    state: LauncherUiState,
    bottomInset: Dp,
    onSelectEdition: (String) -> Unit,
    onPlay: () -> Unit,
    onInstall: () -> Unit,
    onPrepareCurrent: () -> Unit,
    onPickIsoForMissing: () -> Unit,
    onOpenOptions: () -> Unit,
    onOpenSetup: () -> Unit,
) {
    val t = state.theme
    val snap = state.snapshots[state.edition]
    val readiness = snap?.readiness ?: ReadinessState.NEEDS_ISO
    val showAddDisc = Edition.ALL.any { ed ->
        val s = state.snapshots[ed.key]
        s == null || (!s.discReady && s.readiness != ReadinessState.READY)
    }

    BoxWithConstraints(modifier = Modifier.fillMaxSize()) {
        val isLandscape = maxWidth >= 600.dp && maxWidth > maxHeight

        if (isLandscape) {
            Row(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(bottom = bottomInset + 14.dp),
                horizontalArrangement = Arrangement.spacedBy(16.dp),
                verticalAlignment = Alignment.Top,
            ) {
                Column(
                    modifier = Modifier
                        .weight(1.15f)
                        .verticalScroll(rememberScrollState()),
                    verticalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    EditionSwitcherRow(state = state, onSelectEdition = onSelectEdition)
                    ActiveEditionHeroCard(state = state, snap = snap, readiness = readiness)
                }
                Column(
                    modifier = Modifier
                        .weight(0.85f)
                        .verticalScroll(rememberScrollState()),
                    verticalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    if (state.message.isNotBlank()) {
                        MessageBanner(state.message, t)
                    }
                    PlayActionButtons(
                        theme = t,
                        readiness = readiness,
                        showAddDisc = showAddDisc,
                        onPlay = onPlay,
                        onInstall = onInstall,
                        onPrepareCurrent = onPrepareCurrent,
                        onPickIsoForMissing = onPickIsoForMissing,
                        onOpenOptions = onOpenOptions,
                        onOpenSetup = onOpenSetup,
                    )
                }
            }
        } else {
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(14.dp),
            ) {
                EditionSwitcherRow(state = state, onSelectEdition = onSelectEdition)
                ActiveEditionHeroCard(state = state, snap = snap, readiness = readiness)
                if (state.message.isNotBlank()) {
                    MessageBanner(state.message, t)
                }
                PlayActionButtons(
                    theme = t,
                    readiness = readiness,
                    showAddDisc = showAddDisc,
                    onPlay = onPlay,
                    onInstall = onInstall,
                    onPrepareCurrent = onPrepareCurrent,
                    onPickIsoForMissing = onPickIsoForMissing,
                    onOpenOptions = onOpenOptions,
                    onOpenSetup = onOpenSetup,
                )
                Spacer(modifier = Modifier.height(bottomInset + 16.dp))
            }
        }
    }
}

@Composable
private fun EditionSwitcherRow(
    state: LauncherUiState,
    onSelectEdition: (String) -> Unit,
) {
    val t = state.theme
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        for (ed in Edition.ALL) {
            val selected = ed.key == state.edition
            val edSnap = state.snapshots[ed.key]
            val edReady = edSnap?.readiness ?: ReadinessState.NEEDS_ISO
            val (badgeLabel, badgeColor) = when (edReady) {
                ReadinessState.READY -> Txt.s("android.status.ok") to Color(t.ok)
                ReadinessState.NEEDS_INSTALL -> Txt.s("android.install") to Color(t.accent)
                ReadinessState.NEEDS_PREPARE_FIRST,
                ReadinessState.NEEDS_REPREPARE_LAUNCHER_UPDATED -> Txt.s("welcome.continue") to Color(t.accent)
                ReadinessState.NEEDS_ISO -> Txt.s("android.status.absent") to readableDim(t)
            }
            val cardBg by animateColorAsState(
                targetValue = if (selected) Color(t.accent).copy(alpha = 0.18f) else frostedSurfaceColor(t),
                animationSpec = tween(180),
                label = "edBg_${ed.key}",
            )
            val cardBorder by animateColorAsState(
                targetValue = if (selected) Color(t.accent) else Color(t.chipEdge).copy(alpha = 0.6f),
                animationSpec = tween(180),
                label = "edBorder_${ed.key}",
            )
            Surface(
                shape = RoundedCornerShape(16.dp),
                color = cardBg,
                border = BorderStroke(if (selected) 1.5.dp else 1.dp, cardBorder),
                modifier = Modifier
                    .weight(1f)
                    .clip(RoundedCornerShape(16.dp))
                    .clickable { onSelectEdition(ed.key) },
            ) {
                Column(modifier = Modifier.fillMaxWidth()) {
                    Box(
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(3.dp)
                            .background(if (selected) Color(t.accent) else Color.Transparent),
                    )
                    Column(modifier = Modifier.padding(horizontal = 13.dp, vertical = 11.dp)) {
                        Text(
                            text = editionCardTitle(ed.key),
                            color = Color(t.text),
                            fontWeight = FontWeight.Bold,
                            fontSize = 16.sp,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                        )
                        Spacer(modifier = Modifier.height(2.dp))
                        Text(
                            text = formatDiscCode(ed.discId),
                            color = readableDim(t),
                            fontSize = 12.5.sp,
                            fontWeight = FontWeight.SemiBold,
                        )
                        Spacer(modifier = Modifier.height(6.dp))
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                        ) {
                            Box(
                                modifier = Modifier
                                    .size(7.dp)
                                    .clip(CircleShape)
                                    .background(badgeColor),
                            )
                            Text(
                                text = badgeLabel,
                                color = badgeColor,
                                fontSize = 13.5.sp,
                                fontWeight = FontWeight.Bold,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun ActiveEditionHeroCard(
    state: LauncherUiState,
    snap: ModuleState.StatusSnapshot?,
    readiness: ReadinessState,
) {
    val t = state.theme
    val kitVal = if (state.kitPresent) Txt.s("android.status.ok") else Txt.s("android.status.extracting")
    val discVal = when {
        snap?.discReady == true -> Txt.s("android.status.ok")
        snap?.preparedSoExists == true -> Txt.s("android.status.incomplete")
        else -> Txt.s("android.status.absent")
    }
    val modVal = when (readiness) {
        ReadinessState.READY -> Txt.s("android.status.module_ready", "version" to (snap?.installedVersionCode ?: 0L))
        ReadinessState.NEEDS_INSTALL -> Txt.s("android.status.not_installed")
        ReadinessState.NEEDS_REPREPARE_LAUNCHER_UPDATED -> Txt.s("android.status.needs_reprepare")
        else -> Txt.s("android.status.needs_prepare")
    }
    val modColor = when (readiness) {
        ReadinessState.READY -> Color(t.ok)
        ReadinessState.NEEDS_INSTALL, ReadinessState.NEEDS_REPREPARE_LAUNCHER_UPDATED -> Color(t.accent)
        else -> readableDim(t)
    }

    Surface(
        shape = RoundedCornerShape(20.dp),
        color = frostedSurfaceColor(t),
        border = BorderStroke(1.dp, Color(t.chipEdge).copy(alpha = 0.65f)),
        modifier = Modifier.fillMaxWidth(),
    ) {
        Column(modifier = Modifier.fillMaxWidth()) {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(4.dp)
                    .background(
                        Brush.horizontalGradient(listOf(Color(t.barA), Color(t.accent), Color(t.barB))),
                    ),
            )
            Column(
                modifier = Modifier.padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Text(
                    text = Edition.shortName(state.edition),
                    color = Color(t.text),
                    fontSize = 20.sp,
                    lineHeight = 25.sp,
                    fontWeight = FontWeight.Bold,
                    maxLines = 2,
                    overflow = TextOverflow.Ellipsis,
                )
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    StatusPillRow(
                        text = Txt.s("android.status.kit", "value" to kitVal),
                        dotColor = if (state.kitPresent) Color(t.ok) else readableDim(t),
                        theme = t,
                    )
                    StatusPillRow(
                        text = Txt.s("android.status.disc", "value" to discVal),
                        dotColor = if (snap?.discReady == true) Color(t.ok) else readableDim(t),
                        theme = t,
                    )
                    StatusPillRow(
                        text = Txt.s("android.status.module", "value" to modVal),
                        dotColor = modColor,
                        theme = t,
                    )
                }
            }
        }
    }
}

@Composable
private fun StatusPillRow(text: String, dotColor: Color, theme: MetroTheme) {
    val dimCol = readableDim(theme)
    Row(
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        Box(
            modifier = Modifier
                .size(8.dp)
                .clip(CircleShape)
                .background(dotColor),
        )
        Text(
            text = text,
            color = if (dotColor == dimCol) dimCol else Color(theme.text),
            fontSize = 14.5.sp,
            fontWeight = FontWeight.SemiBold,
        )
    }
}

@Composable
private fun PlayActionButtons(
    theme: MetroTheme,
    readiness: ReadinessState,
    showAddDisc: Boolean,
    onPlay: () -> Unit,
    onInstall: () -> Unit,
    onPrepareCurrent: () -> Unit,
    onPickIsoForMissing: () -> Unit,
    onOpenOptions: () -> Unit,
    onOpenSetup: () -> Unit,
) {
    val isDark = theme.name == "dark"
    val (primaryLabel, primaryAction) = when (readiness) {
        ReadinessState.READY -> ("▶  " + Txt.s("main.play")) to onPlay
        ReadinessState.NEEDS_INSTALL -> Txt.s("android.install") to onInstall
        ReadinessState.NEEDS_PREPARE_FIRST,
        ReadinessState.NEEDS_REPREPARE_LAUNCHER_UPDATED -> Txt.s("welcome.continue") to onPrepareCurrent
        ReadinessState.NEEDS_ISO -> Txt.s("welcome.browse") to onPickIsoForMissing
    }
    val ctaBrush = if (isDark) {
        Brush.horizontalGradient(listOf(Color(theme.barA), Color(theme.accent)))
    } else {
        Brush.horizontalGradient(listOf(Color(theme.accent), Color(theme.accent2)))
    }

    Button(
        onClick = primaryAction,
        colors = ButtonDefaults.buttonColors(
            containerColor = Color.Transparent,
            contentColor = Color(theme.onBand),
        ),
        contentPadding = PaddingValues(0.dp),
        shape = RoundedCornerShape(16.dp),
        modifier = Modifier
            .fillMaxWidth()
            .height(60.dp),
    ) {
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(ctaBrush, RoundedCornerShape(16.dp)),
            contentAlignment = Alignment.Center,
        ) {
            Text(
                text = primaryLabel,
                color = Color(theme.onBand),
                fontSize = 18.sp,
                fontWeight = FontWeight.Bold,
                letterSpacing = 0.4.sp,
            )
        }
    }

    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        OutlinedButton(
            onClick = onOpenOptions,
            border = BorderStroke(1.dp, Color(theme.chipEdge).copy(alpha = 0.75f)),
            colors = ButtonDefaults.outlinedButtonColors(
                containerColor = frostedSurfaceColor(theme),
                contentColor = Color(theme.text),
            ),
            shape = RoundedCornerShape(14.dp),
            modifier = Modifier
                .weight(1f)
                .height(52.dp),
        ) {
            Text(text = Txt.s("main.options"), fontSize = 16.sp, fontWeight = FontWeight.Bold)
        }
        if (showAddDisc) {
            OutlinedButton(
                onClick = onOpenSetup,
                border = BorderStroke(1.dp, Color(theme.chipEdge).copy(alpha = 0.75f)),
                colors = ButtonDefaults.outlinedButtonColors(
                    containerColor = frostedSurfaceColor(theme),
                    contentColor = Color(theme.text),
                ),
                shape = RoundedCornerShape(14.dp),
                modifier = Modifier
                    .weight(1f)
                    .height(52.dp),
            ) {
                Text(
                    text = Txt.s("main.other_disc"),
                    fontSize = 15.sp,
                    fontWeight = FontWeight.Bold,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
    }
}

@Composable
private fun SetupScreen(
    state: LauncherUiState,
    bottomInset: Dp,
    onPickIso: () -> Unit,
    onPrepare: () -> Unit,
    onBack: () -> Unit,
) {
    val t = state.theme
    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        if (state.setupBack) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                BackPillButton(theme = t, onClick = onBack)
            }
        }

        Surface(
            shape = RoundedCornerShape(18.dp),
            color = frostedSurfaceColor(t),
            border = BorderStroke(1.dp, Color(t.chipEdge).copy(alpha = 0.65f)),
            modifier = Modifier.fillMaxWidth(),
        ) {
            Column(
                modifier = Modifier.padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Text(
                    text = Txt.s("welcome.body"),
                    color = Color(t.text),
                    fontSize = 15.5.sp,
                    fontWeight = FontWeight.Medium,
                    lineHeight = 22.sp,
                )
                val statusColor = when (state.isoStatusKind) {
                    "ok" -> Color(t.ok)
                    "err" -> Color(t.err)
                    else -> readableDim(t)
                }
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    Box(
                        modifier = Modifier
                            .size(8.dp)
                            .clip(CircleShape)
                            .background(statusColor),
                    )
                    Text(
                        text = state.isoStatusText,
                        color = statusColor,
                        fontSize = 14.5.sp,
                        fontWeight = FontWeight.Bold,
                    )
                }
            }
        }

        if (state.message.isNotBlank()) {
            MessageBanner(state.message, t)
        }

        OutlinedButton(
            onClick = onPickIso,
            border = BorderStroke(1.5.dp, Color(t.accent)),
            colors = ButtonDefaults.outlinedButtonColors(
                containerColor = frostedSurfaceColor(t),
                contentColor = Color(t.text),
            ),
            shape = RoundedCornerShape(14.dp),
            modifier = Modifier
                .fillMaxWidth()
                .height(54.dp),
        ) {
            Text(text = Txt.s("welcome.browse"), fontSize = 16.sp, fontWeight = FontWeight.Bold)
        }

        Button(
            onClick = onPrepare,
            enabled = state.canPrepare,
            colors = ButtonDefaults.buttonColors(
                containerColor = Color(t.accent),
                contentColor = Color(t.onBand),
            ),
            shape = RoundedCornerShape(16.dp),
            modifier = Modifier
                .fillMaxWidth()
                .height(58.dp),
        ) {
            Text(text = Txt.s("welcome.continue"), fontSize = 17.sp, fontWeight = FontWeight.Bold)
        }

        Spacer(modifier = Modifier.height(bottomInset + 16.dp))
    }
}

@Composable
private fun LoadingScreen(
    state: LauncherUiState,
    bottomInset: Dp,
    onCancel: () -> Unit,
) {
    val t = state.theme
    val targetFrac = state.progressFrac.coerceIn(0f, 1f)
    val animatedFrac by animateFloatAsState(
        targetValue = targetFrac,
        animationSpec = tween(220),
        label = "prepareProgress",
    )
    val pct = (targetFrac * 100f).toInt()

    Column(
        modifier = Modifier
            .fillMaxSize()
            .verticalScroll(rememberScrollState()),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        Surface(
            shape = RoundedCornerShape(18.dp),
            color = frostedSurfaceColor(t),
            border = BorderStroke(1.dp, Color(t.chipEdge).copy(alpha = 0.65f)),
            modifier = Modifier.fillMaxWidth(),
        ) {
            Column(
                modifier = Modifier.padding(18.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp),
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.Bottom,
                ) {
                    Text(
                        text = state.progressLabel.ifBlank { Txt.s("prepare.step.kit") },
                        color = Color(t.text),
                        fontSize = 16.5.sp,
                        fontWeight = FontWeight.Bold,
                        modifier = Modifier.weight(1f),
                    )
                    Spacer(modifier = Modifier.width(10.dp))
                    Text(
                        text = "$pct%",
                        color = Color(t.accent),
                        fontSize = 30.sp,
                        fontWeight = FontWeight.Bold,
                    )
                }
                LinearProgressIndicator(
                    progress = { animatedFrac },
                    color = Color(t.barA),
                    trackColor = Color(t.barBg),
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(10.dp)
                        .clip(RoundedCornerShape(5.dp)),
                )
                if (state.lastLog.isNotBlank()) {
                    Surface(
                        shape = RoundedCornerShape(10.dp),
                        color = Color(t.barBg).copy(alpha = 0.6f),
                        modifier = Modifier.fillMaxWidth(),
                    ) {
                        Text(
                            text = state.lastLog,
                            color = readableDim(t),
                            fontSize = 13.5.sp,
                            fontWeight = FontWeight.Medium,
                            maxLines = 3,
                            overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.padding(horizontal = 10.dp, vertical = 8.dp),
                        )
                    }
                }
            }
        }

        if (state.busy) {
            OutlinedButton(
                onClick = onCancel,
                border = BorderStroke(1.dp, Color(t.err)),
                colors = ButtonDefaults.outlinedButtonColors(
                    containerColor = frostedSurfaceColor(t),
                    contentColor = Color(t.err),
                ),
                shape = RoundedCornerShape(14.dp),
                modifier = Modifier
                    .fillMaxWidth()
                    .height(52.dp),
            ) {
                Text(text = Txt.s("prepare.cancel"), fontSize = 16.sp, fontWeight = FontWeight.Bold)
            }
        }

        Spacer(modifier = Modifier.height(bottomInset + 16.dp))
    }
}

@Composable
private fun OptionsScreen(
    state: LauncherUiState,
    bottomInset: Dp,
    onBack: () -> Unit,
    onSelectEdition: (String) -> Unit,
    onSelectTab: (Int) -> Unit,
    onOptionStep: (String, Int) -> Unit,
    onOptionSet: (String, Any) -> Unit,
    onExportLogs: () -> Unit,
    onCalibrateAv: () -> Unit,
    onDismissInstallWarning: () -> Unit = {},
    onPrepareMissingAndInstall: () -> Unit = {},
    onInstallAnyway: () -> Unit = {},
    onCalibratePromptNow: () -> Unit = {},
    onCalibratePromptLater: () -> Unit = {},
) {
    val t = state.theme
    val tabIndex = state.optionsTab.coerceIn(0, MetroConfig.UI_TABS.lastIndex)
    val keys = MetroConfig.UI_TABS[tabIndex].second.filter { k ->
        when (k) {
            "edition" -> state.readyEditions.size >= 2
            "export_logs", "calibrate_av" -> true
            else -> MetroConfig.EDITION_ONLY[k]?.let { it == state.edition } ?: true
        }
    }

    Column(modifier = Modifier.fillMaxSize()) {
        // Options top bar
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                BackPillButton(theme = t, onClick = onBack)
                Text(
                    text = Txt.s("main.options"),
                    color = Color(t.text),
                    fontSize = 21.sp,
                    fontWeight = FontWeight.Bold,
                )
            }
            if (state.readyEditions.size < 2) {
                Surface(
                    shape = RoundedCornerShape(16.dp),
                    color = Color(t.accent).copy(alpha = 0.16f),
                    border = BorderStroke(1.dp, Color(t.accent)),
                ) {
                    Text(
                        text = editionCardTitle(state.edition),
                        color = Color(t.text),
                        fontSize = 13.sp,
                        fontWeight = FontWeight.Bold,
                        modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp),
                    )
                }
            }
        }

        // Unified segmented pill switcher for CE <-> BS options
        if (state.readyEditions.size >= 2) {
            Spacer(modifier = Modifier.height(10.dp))
            Surface(
                shape = RoundedCornerShape(14.dp),
                color = frostedSurfaceColor(t),
                border = BorderStroke(1.dp, Color(t.chipEdge).copy(alpha = 0.6f)),
                modifier = Modifier.fillMaxWidth(),
            ) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(4.dp),
                    horizontalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    for (ed in Edition.ALL) {
                        val selected = ed.key == state.edition
                        val pillBg by animateColorAsState(
                            targetValue = if (selected) Color(t.accent) else Color.Transparent,
                            animationSpec = tween(180),
                            label = "optEd_${ed.key}",
                        )
                        Surface(
                            shape = RoundedCornerShape(10.dp),
                            color = pillBg,
                            modifier = Modifier
                                .weight(1f)
                                .clip(RoundedCornerShape(10.dp))
                                .clickable { onSelectEdition(ed.key) },
                        ) {
                            Box(
                                contentAlignment = Alignment.Center,
                                modifier = Modifier.padding(horizontal = 10.dp, vertical = 9.dp),
                            ) {
                                Text(
                                    text = editionCardTitle(ed.key),
                                    color = if (selected) Color(t.onBand) else Color(t.text),
                                    fontSize = 14.5.sp,
                                    fontWeight = FontWeight.Bold,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                )
                            }
                        }
                    }
                }
            }
        }

        Spacer(modifier = Modifier.height(10.dp))

        // Scrollable tab strip
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState()),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            MetroConfig.UI_TABS.forEachIndexed { idx, (tabName, _) ->
                val active = idx == tabIndex
                val tabBg by animateColorAsState(
                    targetValue = if (active) Color(t.accent) else frostedSurfaceColor(t),
                    animationSpec = tween(160),
                    label = "tabBg_$tabName",
                )
                Surface(
                    shape = RoundedCornerShape(20.dp),
                    color = tabBg,
                    border = BorderStroke(1.dp, if (active) Color(t.accent) else Color(t.chipEdge).copy(alpha = 0.6f)),
                    modifier = Modifier
                        .clip(RoundedCornerShape(20.dp))
                        .clickable { onSelectTab(idx) },
                ) {
                    Text(
                        text = Txt.s("options.tab.$tabName"),
                        color = if (active) Color(t.onBand) else Color(t.text),
                        fontSize = 14.5.sp,
                        fontWeight = FontWeight.Bold,
                        modifier = Modifier.padding(horizontal = 15.dp, vertical = 9.dp),
                    )
                }
            }
        }

        Spacer(modifier = Modifier.height(10.dp))

        if (state.message.isNotBlank()) {
            MessageBanner(state.message, t)
            Spacer(modifier = Modifier.height(8.dp))
        }

        LazyColumn(
            modifier = Modifier.fillMaxSize(),
            verticalArrangement = Arrangement.spacedBy(10.dp),
            contentPadding = PaddingValues(bottom = bottomInset + 18.dp),
        ) {
            items(keys, key = { it }) { key ->
                OptionRow(
                    key = key,
                    state = state,
                    onStep = { dir -> onOptionStep(key, dir) },
                    onSet = { v -> onOptionSet(key, v) },
                    onExportLogs = onExportLogs,
                    onCalibrateAv = onCalibrateAv,
                )
            }
        }
    }
}

@Composable
private fun OptionRow(
    key: String,
    state: LauncherUiState,
    onStep: (Int) -> Unit,
    onSet: (Any) -> Unit,
    onExportLogs: () -> Unit,
    onCalibrateAv: () -> Unit,
) {
    val t = state.theme
    val label = formatOptionLabel(key)
    val hint = formatOptionHint(key)

    Surface(
        shape = RoundedCornerShape(16.dp),
        color = frostedSurfaceColor(t),
        border = BorderStroke(1.dp, Color(t.chipEdge).copy(alpha = 0.6f)),
        modifier = Modifier.fillMaxWidth(),
    ) {
        Column(modifier = Modifier.padding(horizontal = 15.dp, vertical = 12.dp)) {
            if (key == "export_logs" || key == "calibrate_av") {
                val isCal = key == "calibrate_av"
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Column(modifier = Modifier.weight(1f)) {
                        Text(text = label, color = Color(t.text), fontSize = 16.5.sp, fontWeight = FontWeight.Bold)
                        Spacer(modifier = Modifier.height(3.dp))
                        Text(text = hint, color = readableDim(t), fontSize = 13.5.sp, fontWeight = FontWeight.Medium, lineHeight = 19.sp)
                    }
                    Spacer(modifier = Modifier.width(10.dp))
                    Button(
                        onClick = if (isCal) onCalibrateAv else onExportLogs,
                        shape = RoundedCornerShape(12.dp),
                        colors = ButtonDefaults.buttonColors(
                            containerColor = Color(t.accent),
                            contentColor = Color(t.onBand),
                        ),
                    ) {
                        Text(
                            text = if (isCal) Txt.s("main.play") else Txt.s("android.export.logs"),
                            fontSize = 14.sp,
                            fontWeight = FontWeight.Bold,
                        )
                    }
                }
            } else if (key in MetroConfig.BOOLEAN_KEYS) {
                val checked = state.cfg[key] == true
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clickable { onSet(!checked) },
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Column(modifier = Modifier.weight(1f)) {
                        Text(text = label, color = Color(t.text), fontSize = 16.5.sp, fontWeight = FontWeight.Bold)
                        Spacer(modifier = Modifier.height(3.dp))
                        Text(text = hint, color = readableDim(t), fontSize = 13.5.sp, fontWeight = FontWeight.Medium, lineHeight = 19.sp)
                    }
                    Spacer(modifier = Modifier.width(10.dp))
                    Switch(
                        checked = checked,
                        onCheckedChange = { onSet(it) },
                        colors = SwitchDefaults.colors(
                            checkedThumbColor = Color(t.onBand),
                            checkedTrackColor = Color(t.accent),
                        ),
                    )
                }
            } else {
                val chipChoices = directChoicesFor(key, state)
                Text(text = label, color = Color(t.text), fontSize = 16.5.sp, fontWeight = FontWeight.Bold)
                Spacer(modifier = Modifier.height(3.dp))
                Text(text = hint, color = readableDim(t), fontSize = 13.5.sp, fontWeight = FontWeight.Medium, lineHeight = 19.sp)
                Spacer(modifier = Modifier.height(10.dp))
                if (chipChoices != null) {
                    val cur = when (key) {
                        "touch_mode" -> state.touchMode
                        "touch_layout" -> state.touchLayout
                        "touch_haptics" -> state.touchHaptics
                        else -> state.cfg[key]?.toString() ?: ""
                    }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        for ((rawVal, displayVal) in chipChoices) {
                            val selected = cur == rawVal
                            Surface(
                                shape = RoundedCornerShape(10.dp),
                                color = if (selected) Color(t.accent) else Color.Transparent,
                                border = BorderStroke(
                                    1.dp,
                                    if (selected) Color(t.accent) else Color(t.chipEdge).copy(alpha = 0.7f),
                                ),
                                modifier = Modifier
                                    .weight(1f)
                                    .clip(RoundedCornerShape(10.dp))
                                    .clickable { onSet(rawVal) },
                            ) {
                                Box(
                                    contentAlignment = Alignment.Center,
                                    modifier = Modifier.padding(horizontal = 8.dp, vertical = 10.dp),
                                ) {
                                    Text(
                                        text = displayVal,
                                        color = if (selected) Color(t.onBand) else Color(t.text),
                                        fontSize = 14.5.sp,
                                        fontWeight = if (selected) FontWeight.Bold else FontWeight.SemiBold,
                                        textAlign = TextAlign.Center,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis,
                                    )
                                }
                            }
                        }
                    }
                } else {
                    val valueText = formatOptionValue(key, state)
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        StepButton(label = "◀", theme = t, onClick = { onStep(-1) })
                        Surface(
                            shape = RoundedCornerShape(10.dp),
                            color = Color(t.accent).copy(alpha = 0.1f),
                            border = BorderStroke(1.dp, Color(t.chipEdge).copy(alpha = 0.5f)),
                            modifier = Modifier
                                .weight(1f)
                                .padding(horizontal = 10.dp),
                        ) {
                            Text(
                                text = valueText,
                                color = Color(t.text),
                                fontSize = 15.5.sp,
                                fontWeight = FontWeight.Bold,
                                textAlign = TextAlign.Center,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                                modifier = Modifier.padding(horizontal = 10.dp, vertical = 10.dp),
                            )
                        }
                        StepButton(label = "▶", theme = t, onClick = { onStep(1) })
                    }
                }
            }
        }
    }
}

@Composable
private fun BackPillButton(theme: MetroTheme, onClick: () -> Unit) {
    Surface(
        shape = RoundedCornerShape(20.dp),
        color = frostedSurfaceColor(theme),
        border = BorderStroke(1.dp, Color(theme.chipEdge).copy(alpha = 0.7f)),
        modifier = Modifier
            .clip(RoundedCornerShape(20.dp))
            .clickable(onClick = onClick),
    ) {
        Text(
            text = "‹  " + Txt.s("nav.back"),
            color = Color(theme.text),
            fontSize = 14.5.sp,
            fontWeight = FontWeight.Bold,
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 9.dp),
        )
    }
}

@Composable
private fun StepButton(label: String, theme: MetroTheme, onClick: () -> Unit) {
    Surface(
        shape = RoundedCornerShape(10.dp),
        color = Color(theme.accent).copy(alpha = 0.14f),
        border = BorderStroke(1.dp, Color(theme.chipEdge).copy(alpha = 0.7f)),
        modifier = Modifier
            .width(48.dp)
            .height(42.dp)
            .clip(RoundedCornerShape(10.dp))
            .clickable(onClick = onClick),
    ) {
        Box(contentAlignment = Alignment.Center) {
            Text(text = label, color = Color(theme.text), fontSize = 16.sp, fontWeight = FontWeight.Bold)
        }
    }
}

@Composable
private fun MessageBanner(text: String, theme: MetroTheme) {
    Surface(
        shape = RoundedCornerShape(14.dp),
        color = Color(theme.accent).copy(alpha = 0.16f),
        border = BorderStroke(1.dp, Color(theme.accent)),
        modifier = Modifier.fillMaxWidth(),
    ) {
        Text(
            text = text,
            color = Color(theme.text),
            fontSize = 14.5.sp,
            fontWeight = FontWeight.SemiBold,
            lineHeight = 20.sp,
            modifier = Modifier.padding(horizontal = 14.dp, vertical = 10.dp),
        )
    }
}

private fun frostedSurfaceColor(theme: MetroTheme, alpha: Float = -1f): Color {
    val a = if (alpha >= 0f) alpha else if (theme.name == "dark") 0.86f else 0.94f
    return Color(theme.chip).copy(alpha = a)
}

private fun readableDim(theme: MetroTheme): Color =
    if (theme.name == "dark") Color(0xFFB4B8C4) else Color(0xFF4C463B)

private fun editionCardTitle(key: String): String = when (key) {
    "ce_kr" -> "Clazziquai Edition"
    "bs_kr" -> "Black Square"
    else -> Edition.shortName(key)
}

private fun formatDiscCode(discId: String): String =
    if (discId.length == 9) discId.substring(0, 4) + "-" + discId.substring(4) else discId

private fun directChoicesFor(key: String, state: LauncherUiState): List<Pair<String, String>>? {
    val rawList: List<String> = when (key) {
        "edition" -> state.readyEditions
        "touch_mode" -> MetroConfig.TOUCH_MODE_VALUES
        "touch_layout" -> MetroConfig.TOUCH_LAYOUT_VALUES
        "touch_haptics" -> MetroConfig.TOUCH_HAPTICS_VALUES
        else -> MetroConfig.CHOICES[key] ?: return null
    }
    if (rawList.size !in 2..3) return null
    return rawList.map { v -> v to formatSingleValue(key, v, state.theme) }
}

private fun formatOptionLabel(key: String): String = when (key) {
    "touch_mode" -> Txt.s("android.opt.touch_mode")
    "touch_layout" -> Txt.s("android.opt.touch_layout")
    "touch_haptics" -> Txt.s("android.opt.touch_haptics")
    "export_logs" -> Txt.s("android.export.logs")
    else -> Txt.s("opt.$key")
}

private fun formatOptionHint(key: String): String = when (key) {
    "touch_mode" -> Txt.s("android.hint.touch_mode")
    "touch_layout" -> Txt.s("android.hint.touch_layout")
    "touch_haptics" -> Txt.s("android.hint.touch_haptics")
    "export_logs" -> Txt.s("android.hint.export_logs")
    else -> Txt.s("hint.$key")
}

private fun formatOptionValue(key: String, state: LauncherUiState): String {
    if (key == "export_logs" || key == "calibrate_av") return ""
    if (key == "touch_mode") return Txt.s("val.${state.touchMode}")
    if (key == "touch_layout") return formatSingleValue(key, state.touchLayout, state.theme)
    if (key == "touch_haptics") return formatSingleValue(key, state.touchHaptics, state.theme)
    val v = state.cfg[key] ?: return ""
    if (v is Boolean) return Txt.s(if (v) "val.on" else "val.off")
    return formatSingleValue(key, v.toString(), state.theme)
}

private fun formatSingleValue(key: String, s: String, theme: MetroTheme): String {
    if (key == "edition") return editionCardTitle(s)
    return when {
        key == "scale" || key == "internal_scale" -> if (s == "0") Txt.s("val.auto") else "${s}x"
        key == "audio_offset" || key == "video_offset" -> {
            val n = s.toIntOrNull() ?: 0
            if (n == 0) "0 ms" else (if (n > 0) "+$n" else "$n") + " ms"
        }
        key == "high_fps" && s.all { it.isDigit() } -> "$s Hz"
        key == "high_fps" && s == "off" -> "60"
        key == "audio_buf" && s.all { it.isDigit() } -> "$s ms"
        key == "tex_pack" && s !in MetroConfig.TEX_PACK_VALUES -> Txt.s("val.tex_pack.custom", "name" to File(s).name)
        key == "language" -> if (s == "auto") Txt.s("val.auto") else Txt.languageNames()[s] ?: s
        key == "theme" -> if (s == "system") Txt.s("val.system") + " (" + Txt.s("val.${theme.name}") + ")" else Txt.s("val.$s")
        key == "touch_layout" -> Txt.s(if (s == "classic") "android.val.touch_classic" else "android.val.touch_adaptive")
        key == "touch_haptics" -> when (s) {
            "off" -> Txt.s("val.off")
            "low" -> Txt.s("android.val.haptics_low")
            "high" -> Txt.s("android.val.haptics_high")
            else -> Txt.s("android.val.haptics_medium")
        }
        else -> {
            val k1 = "val.$key.$s"
            when {
                Txt.has(k1) -> Txt.s(k1)
                Txt.has("val.$s") -> Txt.s("val.$s")
                else -> s
            }
        }
    }
}

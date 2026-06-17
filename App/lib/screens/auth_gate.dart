import 'package:flutter/material.dart';
import 'package:firebase_auth/firebase_auth.dart';

import '../constants/app_colors.dart';
import 'auth_screen.dart';
import 'onboarding_screen.dart';
import 'root_router.dart';

/// Top-level gate: reacts to Firebase auth state.
///   no user        -> AuthScreen (sign in / sign up)
///   user, no name  -> OnboardingScreen (set display name)
///   user + name     -> RootRouter (robot flow: HomeShell or BLE setup)
class AuthGate extends StatefulWidget {
  const AuthGate({super.key});

  @override
  State<AuthGate> createState() => _AuthGateState();
}

class _AuthGateState extends State<AuthGate> {
  @override
  Widget build(BuildContext context) {
    return StreamBuilder<User?>(
      stream: FirebaseAuth.instance.authStateChanges(),
      builder: (context, snap) {
        if (snap.connectionState == ConnectionState.waiting) {
          return const Scaffold(
            body: Center(child: CircularProgressIndicator(color: AppColors.primary)),
          );
        }
        final user = snap.data;
        if (user == null) return const AuthScreen();
        if ((user.displayName ?? '').trim().isEmpty) {
          // After the name is saved, re-evaluate (User.reload() updated it).
          return OnboardingScreen(onDone: () => setState(() {}));
        }
        return const RootRouter();
      },
    );
  }
}

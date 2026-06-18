import 'dart:convert';
import 'package:http/http.dart' as http;

/// Minimal Google Gemini client for vision insights. The API key is provided at
/// build time (`--dart-define=GEMINI_API_KEY=...`) so it isn't committed.
///
/// NOTE: for production the key should live behind a proxy (e.g. a Firebase
/// Cloud Function) rather than in the client — this direct call is fine for
/// dev / internal builds.
class GeminiService {
  static const String _key = String.fromEnvironment('GEMINI_API_KEY');
  static const String _model = 'gemini-2.0-flash';

  bool get configured => _key.isNotEmpty;

  /// Send a JPEG + prompt to Gemini, return the model's text reply.
  Future<String> analyzeImage(List<int> jpeg, String prompt) async {
    if (!configured) {
      throw 'No Gemini API key — build with --dart-define=GEMINI_API_KEY=…';
    }
    final uri = Uri.parse(
        'https://generativelanguage.googleapis.com/v1beta/models/$_model:generateContent?key=$_key');
    final res = await http
        .post(uri,
            headers: {'Content-Type': 'application/json'},
            body: jsonEncode({
              'contents': [
                {
                  'parts': [
                    {'text': prompt},
                    {
                      'inline_data': {
                        'mime_type': 'image/jpeg',
                        'data': base64Encode(jpeg),
                      }
                    },
                  ]
                }
              ],
            }))
        .timeout(const Duration(seconds: 30));
    if (res.statusCode != 200) {
      throw 'Gemini error ${res.statusCode}';
    }
    final j = jsonDecode(res.body) as Map<String, dynamic>;
    final text = j['candidates']?[0]?['content']?['parts']?[0]?['text'];
    if (text is String && text.trim().isNotEmpty) return text.trim();
    throw 'Gemini returned no insight';
  }
}

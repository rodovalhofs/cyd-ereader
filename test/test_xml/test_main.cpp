#include <unity.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "xml/Tokenizer.h"

using namespace cyd::xml;

namespace {
// Registra os eventos como texto legível: <a k="v">, </a>, "texto" (pedaços de texto consecutivos juntados).
class Recorder : public Handler {
 public:
  void startElement(const char* name, const Attr* attrs, size_t n) override {
    flushText();
    log += "<";
    log += name;
    for (size_t i = 0; i < n; ++i) {
      log += " ";
      log += attrs[i].name;
      log += "=\"";
      log.append(attrs[i].value, attrs[i].valueLen);
      log += "\"";
      TEST_ASSERT_EQUAL(std::strlen(attrs[i].value), attrs[i].valueLen);
    }
    log += ">";
  }
  void endElement(const char* name) override {
    flushText();
    log += "</";
    log += name;
    log += ">";
  }
  void text(const char* s, size_t n) override {
    TEST_ASSERT_TRUE(n > 0);
    pending.append(s, n);
  }
  void flushText() {
    if (pending.empty()) return;
    log += "\"" + pending + "\"";
    pending.clear();
  }
  std::string done() {
    flushText();
    return log;
  }
  std::string log, pending;
};

std::string parse(const std::string& in, size_t chunk = 0) {
  static Tokenizer t;  // estático, como no aparelho (não fica na pilha)
  Recorder r;
  t.reset(r);
  const auto* p = reinterpret_cast<const uint8_t*>(in.data());
  if (chunk == 0) {
    t.feed(p, in.size());
  } else {
    for (size_t i = 0; i < in.size(); i += chunk) t.feed(p + i, std::min(chunk, in.size() - i));
  }
  t.finish();
  return r.done();
}

// O resultado não pode depender de como a entrada foi fatiada.
void checkChunking(const std::string& in) {
  const std::string whole = parse(in);
  for (size_t c : {size_t(1), size_t(2), size_t(3), size_t(7), size_t(64)})
    TEST_ASSERT_EQUAL_STRING_MESSAGE(whole.c_str(), parse(in, c).c_str(), in.substr(0, 40).c_str());
}
}  // namespace

void test_elements_attributes_and_text() {
  TEST_ASSERT_EQUAL_STRING("<p class=\"x\" id=\"y\">\"Olá \"<b>\"mundo\"</b></p>",
                           parse("<p class=\"x\" id='y'>Olá <b>mundo</b></p>").c_str());
}

void test_self_closing_emits_start_and_end() {
  TEST_ASSERT_EQUAL_STRING("<br></br><img src=\"a.png\"></img>", parse("<br/><img src=\"a.png\" />").c_str());
}

void test_xml_and_html_entities() {
  TEST_ASSERT_EQUAL_STRING("<p>\"a<b & \"'\xC2\xA0\xE2\x80\x94\xE2\x80\xA6\xC2\xAB\xC3\xA7\xC2\xBB\"</p>",
                           parse("<p>a&lt;b &amp; &quot;&apos;&nbsp;&mdash;&hellip;&laquo;&ccedil;&raquo;</p>").c_str());
}

void test_numeric_references() {
  TEST_ASSERT_EQUAL_STRING("\"A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80\"", parse("&#65;&#xE9;&#x20AC;&#128512;").c_str());
  // Inválidas viram U+FFFD: surrogate, acima de U+10FFFF, zero.
  TEST_ASSERT_EQUAL_STRING("\"\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\"", parse("&#xD800;&#1114112;&#0;").c_str());
}

void test_unknown_and_unterminated_entities_are_literal() {
  TEST_ASSERT_EQUAL_STRING("\"&foo; &amp x & y\"", parse("&foo; &amp x & y").c_str());
  std::string longName = "&" + std::string(300, 'a') + ";";
  TEST_ASSERT_EQUAL_STRING(("\"" + longName + "\"").c_str(), parse(longName).c_str());
}

void test_entities_in_attribute_values() {
  TEST_ASSERT_EQUAL_STRING("<a href=\"x?a=1&b=2\"></a>", parse("<a href=\"x?a=1&amp;b=2\"></a>").c_str());
}

void test_comments_pi_doctype_are_skipped() {
  const char* doc =
      "\xEF\xBB\xBF<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
      "<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.1//EN\" \"http://www.w3.org/TR/xhtml11/DTD/xhtml11.dtd\" "
      "[ <!ENTITY foo \"bar\"> ]>"
      "<html><!-- comentário com <tags> e -- traços --><p>x</p></html>";
  TEST_ASSERT_EQUAL_STRING("\"\n\"<html><p>\"x\"</p></html>", parse(doc).c_str());
}

void test_cdata_is_raw_text() {
  TEST_ASSERT_EQUAL_STRING("<p>\"a <b> &amp; ]] c\"</p>", parse("<p><![CDATA[a <b> &amp; ]] c]]></p>").c_str());
}

void test_malformed_input_is_tolerated() {
  // Atributo sem aspas, sem valor, & solto, < solto, fechamento órfão, tags cruzadas.
  TEST_ASSERT_EQUAL_STRING("<p class=\"a\" hidden=\"\">\"x & y < 3\"</p></b>",
                           parse("<p class=a hidden>x & y < 3</p></b>").c_str());
  TEST_ASSERT_EQUAL_STRING("<b><i>\"x\"</b></i>", parse("<b><i>x</b></i>").c_str());
}

void test_truncated_tag_at_end_is_dropped() {
  TEST_ASSERT_EQUAL_STRING("<p>\"texto\"", parse("<p>texto<p class=\"trunc").c_str());
  TEST_ASSERT_EQUAL_STRING("<p>\"texto\"", parse("<p>texto<!-- sem fim").c_str());
}

void test_long_names_and_values_are_truncated_not_overflowed() {
  std::string big(70000, 'x');
  std::string doc = "<img src=\"data:" + big + "\" alt=\"capa\" style='" + std::string(16000, 'y') + "'/>";
  std::string out = parse(doc);
  TEST_ASSERT_TRUE(out.size() < 4000);
  TEST_ASSERT_TRUE(out.find("alt=\"capa\"") != std::string::npos);  // atributos depois do gigante sobrevivem
  std::string name(500, 'n');
  std::string out2 = parse("<" + name + ">t</" + name + ">");
  TEST_ASSERT_EQUAL_STRING(("<" + std::string(kMaxName, 'n') + ">\"t\"</" + std::string(kMaxName, 'n') + ">").c_str(),
                           out2.c_str());
}

void test_too_many_attributes_are_dropped() {
  std::string doc = "<a";
  for (int i = 0; i < 40; ++i) doc += " a" + std::to_string(i) + "=\"v\"";
  doc += " alt=\"x\">";
  std::string out = parse(doc);
  TEST_ASSERT_TRUE(out.find("a0=\"v\"") != std::string::npos);
  TEST_ASSERT_TRUE(out.find("a39") == std::string::npos);
}

void test_results_do_not_depend_on_chunking() {
  checkChunking("\xEF\xBB\xBF<?xml version=\"1.0\"?><!DOCTYPE x [<!ENTITY a \"b\">]><r a='1&amp;2'>t&mdash;u<!--c--><![CDATA[<z>]]>&#xE9;&bogus; & <br/></r>");
  checkChunking("<p class=a hidden>x & y < 3</p></b><p>texto<p class=\"trunc");
}

void test_deep_nesting_has_no_recursion() {
  std::string doc;
  for (int i = 0; i < 20000; ++i) doc += "<div>";
  doc += "x";
  for (int i = 0; i < 20000; ++i) doc += "</div>";
  static Tokenizer t;
  struct Count : Handler {
    int starts = 0, ends = 0;
    void startElement(const char*, const Attr*, size_t) override { ++starts; }
    void endElement(const char*) override { ++ends; }
  } c;
  t.reset(c);
  t.feed(reinterpret_cast<const uint8_t*>(doc.data()), doc.size());
  t.finish();
  TEST_ASSERT_EQUAL(20000, c.starts);
  TEST_ASSERT_EQUAL(20000, c.ends);
}

void test_memory_is_bounded() {
  printf("sizeof(Tokenizer) = %u bytes\n", static_cast<unsigned>(sizeof(Tokenizer)));
  TEST_ASSERT_TRUE(sizeof(Tokenizer) <= 1600);
}

void test_local_name_helper() {
  TEST_ASSERT_EQUAL_STRING("title", localName("dc:title"));
  TEST_ASSERT_EQUAL_STRING("p", localName("p"));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_elements_attributes_and_text);
  RUN_TEST(test_self_closing_emits_start_and_end);
  RUN_TEST(test_xml_and_html_entities);
  RUN_TEST(test_numeric_references);
  RUN_TEST(test_unknown_and_unterminated_entities_are_literal);
  RUN_TEST(test_entities_in_attribute_values);
  RUN_TEST(test_comments_pi_doctype_are_skipped);
  RUN_TEST(test_cdata_is_raw_text);
  RUN_TEST(test_malformed_input_is_tolerated);
  RUN_TEST(test_truncated_tag_at_end_is_dropped);
  RUN_TEST(test_long_names_and_values_are_truncated_not_overflowed);
  RUN_TEST(test_too_many_attributes_are_dropped);
  RUN_TEST(test_results_do_not_depend_on_chunking);
  RUN_TEST(test_deep_nesting_has_no_recursion);
  RUN_TEST(test_memory_is_bounded);
  RUN_TEST(test_local_name_helper);
  return UNITY_END();
}
